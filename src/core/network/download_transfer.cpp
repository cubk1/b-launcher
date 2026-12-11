#include <core/base/format.hpp>
#include <core/base/fs.hpp>
#include <core/base/hash.hpp>
#include <core/base/strings.hpp>
#include <core/base/thread_pool.hpp>

#include "core/network/download_client_impl.hpp"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace b_launcher_base::net::detail
{

std::size_t
download_client_impl::on_write (char *data, std::size_t size,
                                std::size_t count, void *user)
{
  auto *t = static_cast<transfer *> (user);
  auto n = size * count;
  if (t->job)
    return t->owner->on_segment_write (*t, data, n);
  if (t->task->size >= 0
      && t->received + n > static_cast<std::uint64_t> (t->task->size))
    {
      t->write_error = make_error (
          errc::size_mismatch,
          sformat ("response larger than expected {} bytes", t->task->size));
      return 0;
    }
  t->received += n;
  t->owner->pulled += n;
  if (t->owner->progress)
    t->owner->progress->add_done (n);
  if (t->buffered)
    {
      t->buffer.append (data, n);
      return n;
    }
  if (t->hash_inline)
    t->hasher.update (data, n);
  t->staging.append (data, n);
  if (t->staging.size () >= staging_limit)
    {
      auto r = flush (*t);
      if (!r)
        {
          t->write_error = std::move (r).err ();
          return 0;
        }
    }
  return n;
}

std::size_t
download_client_impl::on_header (char *data, std::size_t size,
                                 std::size_t count, void *user)
{
  auto &t = *static_cast<transfer *> (user);
  std::string_view line (data, size * count);
  if (line.starts_with ("HTTP/"))
    t.content_range.clear ();
  auto colon = line.find (':');
  if (colon != std::string_view::npos
      && iequals (line.substr (0, colon), "Content-Range"))
    t.content_range = trim (line.substr (colon + 1));
  return size * count;
}

result<void>
download_client_impl::flush (transfer &t)
{
  if (t.staging.empty ())
    return b_launcher_base::ok ();
  auto r = t.job ? t.job->file.write_at (t.staged_at, t.staging.data (),
                                         t.staging.size ())
                 : t.file.write_all (t.staging.data (), t.staging.size ());
  t.staging.clear ();
  return r;
}

void
download_client_impl::configure (transfer &t, const network_settings &settings,
                                 const std::string &proxy, bool multiplex)
{
  t.easy = acquire_easy ();
  auto *easy = t.easy;
  if (!easy)
    return;
  apply_common_options (easy, settings, proxy);
  curl_easy_setopt (easy, CURLOPT_SHARE, shared_handle ());
  curl_easy_setopt (easy, CURLOPT_URL, t.url.c_str ());
  curl_easy_setopt (easy, CURLOPT_PRIVATE, &t);
  curl_easy_setopt (easy, CURLOPT_WRITEFUNCTION,
                    &download_client_impl::on_write);
  curl_easy_setopt (easy, CURLOPT_WRITEDATA, &t);
  if (t.job)
    {
      curl_easy_setopt (easy, CURLOPT_HEADERFUNCTION,
                        &download_client_impl::on_header);
      curl_easy_setopt (easy, CURLOPT_HEADERDATA, &t);
    }
  curl_easy_setopt (easy, CURLOPT_ERRORBUFFER, t.error_buffer);
  curl_easy_setopt (easy, CURLOPT_FAILONERROR, 1L);
  curl_easy_setopt (easy, CURLOPT_BUFFERSIZE,
                    static_cast<long> (options.receive_buffer));
  if (multiplex)
    {
      curl_easy_setopt (easy, CURLOPT_HTTP_VERSION,
                        static_cast<long> (CURL_HTTP_VERSION_2TLS));
      curl_easy_setopt (easy, CURLOPT_PIPEWAIT, 1L);
    }
  else
    curl_easy_setopt (easy, CURLOPT_HTTP_VERSION,
                      static_cast<long> (CURL_HTTP_VERSION_1_1));
}

std::unique_ptr<transfer>
download_client_impl::start (const download_task &task, std::size_t index,
                             unsigned attempt,
                             const network_settings &settings,
                             const std::string &proxy,
                             std::optional<std::size_t> url_index, bool fresh)
{
  auto t = std::make_unique<transfer> ();
  t->owner = this;
  t->task = &task;
  t->index = index;
  t->attempt = attempt;
  t->url = task.urls[url_index ? *url_index : choose_url (task, attempt)];
  t->source = host_of (t->url);
  t->started = std::chrono::steady_clock::now ();
  t->sampled_at = t->started;
  t->buffered
      = task.size >= 0
        && static_cast<std::size_t> (task.size) <= options.memory_threshold;
  t->hash_inline = !t->buffered && task.sha1.has_value ();
  if (t->buffered)
    t->buffer.reserve (static_cast<std::size_t> (task.size));
  else
    {
      if (auto r = ensure_dir (task.target.parent_path ()); !r)
        {
          t->write_error = std::move (r).err ();
          return t;
        }
      t->temp = fs::temp_sibling (task.target);
      auto file
          = fs::native_file::open (t->temp, fs::native_file::mode::write);
      if (!file)
        {
          t->write_error = std::move (file).err ();
          return t;
        }
      t->file = std::move (*file);
      t->staging.reserve (staging_limit + options.receive_buffer);
    }
  configure (*t, settings, proxy, options.http2 && !fresh);
  if (t->easy)
    curl_multi_add_handle (multi, t->easy);
  return t;
}

void
download_client_impl::discard (transfer &t)
{
  if (t.file.is_open ())
    (void)t.file.close ();
  if (!t.temp.empty ())
    (void)fs::remove_file (t.temp);
  if (progress && t.received)
    progress->sub_done (t.received);
}

void
download_client_impl::fail (transfer &t, error reason, bool retryable)
{
  discard (t);
  push_completion (
      { t.index, t.attempt, t.url, std::move (reason), retryable, 0 });
}

std::optional<error>
download_client_impl::content_error (transfer &t)
{
  const auto &task = *t.task;
  if (task.size >= 0 && t.received != static_cast<std::uint64_t> (task.size))
    return make_error (errc::size_mismatch,
                       sformat ("expected {} bytes, got {}", task.size,
                                t.received));
  if (task.sha1)
    {
      if (!t.digest)
        t.digest
            = t.buffered ? sha1::digest (t.buffer.data (), t.buffer.size ())
                         : t.hasher.finish ();
      if (*t.digest != *task.sha1)
        return make_error (errc::checksum_mismatch,
                           sformat ("sha1 mismatch for {}", t.url));
    }
  return std::nullopt;
}

void
download_client_impl::finish_buffered (std::unique_ptr<transfer> t)
{
  ++io_outstanding;
  std::uint64_t held = t->buffer.capacity ();
  io_backlog += held;
  auto *raw = t.release ();
  thread_pool::io ().post ([this, raw, held] {
    std::unique_ptr<transfer> owned (raw);
    const auto &task = *owned->task;
    completion done { owned->index, owned->attempt, owned->url,
                      std::nullopt, true,           owned->received };
    done.failure = content_error (*owned);
    if (!done.failure)
      {
        auto r = ensure_dir (task.target.parent_path ());
        if (r)
          {
            auto temp = fs::temp_sibling (task.target);
            auto file
                = fs::native_file::open (temp, fs::native_file::mode::write);
            if (file)
              {
                r = file->write_all (owned->buffer.data (),
                                     owned->buffer.size ());
                auto closed = file->close ();
                if (r)
                  r = std::move (closed);
                if (r)
                  r = fs::rename_file (temp, task.target);
                if (!r)
                  (void)fs::remove_file (temp);
              }
            else
              r = std::move (file).err ();
          }
        if (r && task.executable)
          r = fs::set_executable (task.target);
        if (!r)
          {
            done.failure = std::move (r).err ();
            done.retryable = false;
          }
      }
    if (done.failure && progress)
      progress->sub_done (owned->received);
    owned.reset ();
    io_backlog -= held;
    push_completion (std::move (done));
    --io_outstanding;
  });
}

void
download_client_impl::finish_streamed (std::unique_ptr<transfer> t)
{
  if (auto r = flush (*t); !r)
    return fail (*t, std::move (r).err (), false);
  if (auto r = t->file.close (); !r)
    return fail (*t, std::move (r).err (), false);
  if (auto reason = content_error (*t))
    return fail (*t, std::move (*reason), true);
  ++io_outstanding;
  auto *raw = t.release ();
  thread_pool::io ().post ([this, raw] {
    std::unique_ptr<transfer> owned (raw);
    const auto &task = *owned->task;
    completion done { owned->index, owned->attempt, owned->url,
                      std::nullopt, true,           owned->received };
    auto r = fs::rename_file (owned->temp, task.target);
    if (r && task.executable)
      r = fs::set_executable (task.target);
    if (!r)
      {
        (void)fs::remove_file (owned->temp);
        done.failure = std::move (r).err ();
        done.retryable = false;
        if (progress)
          progress->sub_done (owned->received);
      }
    push_completion (std::move (done));
    --io_outstanding;
  });
}

void
download_client_impl::on_done (std::unique_ptr<transfer> t, CURLcode code)
{
  curl_multi_remove_handle (multi, t->easy);
  long status = 0;
  curl_easy_getinfo (t->easy, CURLINFO_RESPONSE_CODE, &status);
  char *effective = nullptr;
  curl_easy_getinfo (t->easy, CURLINFO_EFFECTIVE_URL, &effective);
  std::string effective_url = effective ? effective : t->url;
  curl_easy_setopt (t->easy, CURLOPT_ERRORBUFFER, nullptr);
  release_easy (t->easy);
  t->easy = nullptr;
  bool redirected = host_of (effective_url) != host_of (t->url);
  if (task_has_alternatives (*t))
    record (*t, code == CURLE_OK);
  if (host_failure (code, status))
    {
      note_host (t->url, false);
      if (redirected)
        note_host (effective_url, false);
    }
  else if (code == CURLE_OK)
    {
      note_host (t->url, true);
      if (redirected)
        note_host (effective_url, true);
    }
  if (code != CURLE_OK)
    {
      error reason
          = t->write_error
                ? *t->write_error
                : curl_failure (
                      code, t->error_buffer,
                      redirected ? t->url + " -> " + effective_url : t->url);
      bool retryable
          = !t->write_error || t->write_error->code == errc::size_mismatch;
      return fail (*t, std::move (reason), retryable);
    }
  if (t->buffered)
    finish_buffered (std::move (t));
  else
    finish_streamed (std::move (t));
}

}
