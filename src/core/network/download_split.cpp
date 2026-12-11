#include <core/base/format.hpp>
#include <core/base/fs.hpp>
#include <core/base/hash.hpp>
#include <core/base/strings.hpp>
#include <core/base/thread_pool.hpp>

#include "core/network/download_client_impl.hpp"

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace b_launcher_base::net::detail
{

namespace
{

constexpr unsigned split_connections = 8;
constexpr std::uint64_t split_piece = 1u << 20;
constexpr std::uint64_t help_piece = 256u << 10;
constexpr double help_warmup = 1.0;
constexpr double help_seconds = 1.5;
constexpr unsigned help_connections = 16;
constexpr double stall_after = 2.0;
constexpr double stall_rate = 24u << 10;
constexpr unsigned stall_races = 16;
constexpr unsigned stall_restarts = 3;

struct byte_range
{
  std::uint64_t begin = 0;
  std::uint64_t end = 0;
  std::optional<std::uint64_t> total;
};

std::optional<byte_range>
parse_content_range (std::string_view value)
{
  value = trim (value);
  if (value.size () < 6 || !iequals (value.substr (0, 6), "bytes "))
    return std::nullopt;
  value = trim (value.substr (6));
  auto dash = value.find ('-');
  auto slash = value.find ('/');
  if (dash == std::string_view::npos || slash == std::string_view::npos
      || slash <= dash)
    return std::nullopt;
  auto number = [] (std::string_view text, std::uint64_t &out) {
    auto [end, error]
        = std::from_chars (text.data (), text.data () + text.size (), out);
    return error == std::errc () && end == text.data () + text.size ();
  };
  byte_range range;
  if (!number (value.substr (0, dash), range.begin)
      || !number (value.substr (dash + 1, slash - dash - 1), range.end)
      || range.end < range.begin)
    return std::nullopt;
  auto total = value.substr (slash + 1);
  if (total != "*")
    {
      std::uint64_t size = 0;
      if (!number (total, size) || size <= range.end)
        return std::nullopt;
      range.total = size;
    }
  return range;
}

std::uint64_t
written (const split_job &job)
{
  std::uint64_t sum = 0;
  for (const auto &s : job.segments)
    sum += s.pos - s.begin;
  return sum;
}

unsigned
job_connections (const std::vector<std::unique_ptr<split_job>> &all)
{
  unsigned sum = 0;
  for (const auto &job : all)
    sum += job->connections;
  return sum;
}

std::uint64_t
left_of (const transfer &t)
{
  if (t.job)
    {
      const auto &seg = t.job->segments[t.segment_index];
      return seg.end > seg.pos ? seg.end - seg.pos : 0;
    }
  if (t.task->size < 0)
    return 0;
  auto size = static_cast<std::uint64_t> (t.task->size);
  return size > t.received ? size - t.received : 0;
}

void
sample (transfer &t, std::chrono::steady_clock::time_point now)
{
  auto span = std::chrono::duration<double> (now - t.sampled_at).count ();
  if (span < 1.0)
    return;
  t.recent = (t.received - t.sampled) / span;
  t.sampled = t.received;
  t.sampled_at = now;
}

}

std::size_t
download_client_impl::on_segment_write (transfer &t, const char *data,
                                        std::size_t n)
{
  auto &job = *t.job;
  auto &seg = job.segments[t.segment_index];
  if (!t.range_checked)
    {
      t.range_checked = true;
      long status = 0;
      curl_easy_getinfo (t.easy, CURLINFO_RESPONSE_CODE, &status);
      t.response_size = static_cast<std::uint64_t> (job.task->size);
      if (status == 206)
        {
          auto range = parse_content_range (t.content_range);
          if (!range || range->begin != t.requested_begin
              || range->end > t.requested_end
              || (range->total && *range->total != t.response_size))
            {
              t.write_error = make_error (errc::size_mismatch,
                                          "invalid content range");
              return 0;
            }
          t.response_size = range->end - range->begin + 1;
          job.ranges = true;
        }
      else if (seg.pos != 0)
        {
          t.range_ignored = true;
          return 0;
        }
      curl_off_t length = -1;
      curl_easy_getinfo (t.easy, CURLINFO_CONTENT_LENGTH_DOWNLOAD_T, &length);
      if (length >= 0
          && static_cast<std::uint64_t> (length) != t.response_size)
        {
          t.write_error = make_error (errc::size_mismatch,
                                      "unexpected response size");
          return 0;
        }
    }
  if (n > t.response_size - t.received)
    {
      t.write_error = make_error (errc::size_mismatch,
                                  "response larger than expected");
      return 0;
    }
  auto room = seg.end - seg.pos;
  auto take = static_cast<std::size_t> (std::min<std::uint64_t> (room, n));
  if (take > 0)
    {
      if (t.staging.empty ())
        t.staged_at = seg.pos;
      t.staging.append (data, take);
      seg.pos += take;
      t.received += take;
      pulled += take;
      if (progress)
        progress->add_done (take);
      if (t.staging.size () >= staging_limit)
        if (auto r = flush (t); !r)
          {
            t.write_error = std::move (r).err ();
            return 0;
          }
    }
  if (take < n)
    {
      t.reached_end = true;
      return 0;
    }
  return n;
}

std::unique_ptr<transfer>
download_client_impl::start_segment (split_job &job, std::size_t which,
                                     const network_settings &settings,
                                     const std::string &proxy)
{
  auto &seg = job.segments[which];
  auto t = std::make_unique<transfer> ();
  t->owner = this;
  t->task = job.task;
  t->index = job.index;
  t->attempt = job.attempt + seg.attempt;
  t->url = job.task->urls[choose_url (*job.task, t->attempt)];
  t->source = host_of (t->url);
  t->started = std::chrono::steady_clock::now ();
  t->sampled_at = t->started;
  t->job = &job;
  t->segment_index = which;
  t->requested_begin = seg.pos;
  t->requested_end = seg.end - 1;
  t->staging.reserve (staging_limit + options.receive_buffer);
  configure (*t, settings, proxy, false);
  if (!t->easy)
    return t;
  if (!job.no_ranges)
    {
      auto range = sformat ("{}-{}", seg.pos, seg.end - 1);
      curl_easy_setopt (t->easy, CURLOPT_RANGE, range.c_str ());
    }
  curl_multi_add_handle (multi, t->easy);
  seg.active = t.get ();
  ++job.connections;
  job.url = t->url;
  return t;
}

void
download_client_impl::drop_transfers (split_job &job)
{
  for (auto &seg : job.segments)
    {
      if (!seg.active)
        continue;
      auto *easy = seg.active->easy;
      seg.active = nullptr;
      curl_multi_remove_handle (multi, easy);
      release_easy (easy);
      active.erase (easy);
    }
  job.connections = 0;
}

void
download_client_impl::remove_job (split_job &job)
{
  auto it = std::find_if (jobs.begin (), jobs.end (),
                          [&] (const auto &j) { return j.get () == &job; });
  if (it != jobs.end ())
    jobs.erase (it);
}

void
download_client_impl::fail_job (split_job &job, error reason, bool retryable)
{
  drop_transfers (job);
  (void)job.file.close ();
  (void)fs::remove_file (job.temp);
  if (progress)
    progress->sub_done (written (job));
  push_completion (
      { job.index, job.attempt, job.url, std::move (reason), retryable, 0 });
  remove_job (job);
}

void
download_client_impl::finish_job (split_job &job)
{
  if (auto r = job.file.close (); !r)
    return fail_job (job, std::move (r).err (), false);
  const auto *task = job.task;
  completion done { job.index, job.attempt,
                    job.url,   std::nullopt,
                    true,      static_cast<std::uint64_t> (task->size) };
  auto temp = job.temp;
  remove_job (job);
  ++io_outstanding;
  thread_pool::io ().post ([this, task, temp, done] () mutable {
    if (task->sha1)
      {
        auto digest = sha1_file (temp);
        if (!digest)
          {
            done.failure = std::move (digest).err ();
            done.retryable = false;
          }
        else if (*digest != *task->sha1)
          done.failure
              = make_error (errc::checksum_mismatch,
                            sformat ("sha1 mismatch for {}", done.url));
      }
    if (!done.failure)
      {
        auto r = fs::rename_file (temp, task->target);
        if (r && task->executable)
          r = fs::set_executable (task->target);
        if (!r)
          {
            done.failure = std::move (r).err ();
            done.retryable = false;
          }
      }
    if (done.failure)
      {
        (void)fs::remove_file (temp);
        if (progress)
          progress->sub_done (done.bytes);
      }
    push_completion (std::move (done));
    --io_outstanding;
  });
}

void
download_client_impl::on_segment_done (std::unique_ptr<transfer> t,
                                       CURLcode code)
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
  auto &job = *t->job;
  auto &seg = job.segments[t->segment_index];
  seg.active = nullptr;
  --job.connections;
  if (auto r = flush (*t); !r)
    return fail_job (job, std::move (r).err (), false);
  if (t->write_error)
    return fail_job (job, *t->write_error,
                     t->write_error->code == errc::size_mismatch);
  bool fine
      = code == CURLE_OK || (code == CURLE_WRITE_ERROR && t->reached_end);
  if (task_has_alternatives (*t))
    record (*t, fine);
  if (host_failure (code, status))
    {
      note_host (t->url, false);
      if (host_of (effective_url) != host_of (t->url))
        note_host (effective_url, false);
    }
  else if (fine)
    note_host (t->url, true);
  if (t->range_ignored)
    {
      rangeless.insert (t->source);
      if (collapse (job))
        return;
      s_log.debug ("{} ignores ranges, {} comes over one connection",
                   host_of (effective_url), path_to_utf8 (job.task->target));
      drop_transfers (job);
      if (progress)
        progress->sub_done (written (job));
      auto size = static_cast<std::uint64_t> (job.task->size);
      job.segments.assign (1, segment { 0, 0, size, 0, nullptr });
      job.ranges = false;
      job.no_ranges = true;
      return;
    }
  if (fine && seg.pos >= seg.end)
    {
      bool complete = std::all_of (
          job.segments.begin (), job.segments.end (),
          [] (const segment &s) { return !s.active && s.pos >= s.end; });
      if (complete)
        finish_job (job);
      return;
    }
  error reason
      = fine ? make_error (errc::size_mismatch,
                           sformat ("connection ended at byte {} of {}",
                                    seg.pos, seg.end))
             : curl_failure (code, t->error_buffer, t->url);
  if (++seg.attempt >= max_attempts (*job.task))
    return fail_job (job, std::move (reason), false);
  s_log.debug ("range of {} again after: {}", path_to_utf8 (job.task->target),
               reason.message);
  if ((job.no_ranges || seg.pos >= seg.end) && seg.pos > seg.begin)
    {
      if (progress)
        progress->sub_done (seg.pos - seg.begin);
      seg.pos = seg.begin;
    }
}

bool
download_client_impl::collapse (split_job &job)
{
  auto size = static_cast<std::uint64_t> (job.task->size);
  segment *carrier = nullptr;
  for (auto &seg : job.segments)
    {
      const auto *t = seg.active;
      if (!t || !t->range_checked || t->requested_begin > seg.pos
          || t->requested_begin + t->response_size < size)
        continue;
      if (!carrier || seg.pos < carrier->pos)
        carrier = &seg;
    }
  if (!carrier)
    return false;
  auto from = carrier->end;
  for (auto &seg : job.segments)
    {
      if (&seg == carrier || seg.begin < from)
        continue;
      if (seg.active)
        {
          auto *easy = seg.active->easy;
          seg.active = nullptr;
          curl_multi_remove_handle (multi, easy);
          release_easy (easy);
          active.erase (easy);
          --job.connections;
        }
      if (progress && seg.pos > seg.begin)
        progress->sub_done (seg.pos - seg.begin);
      seg.begin = seg.end;
      seg.pos = seg.end;
    }
  carrier->end = size;
  job.ranges = false;
  job.no_ranges = true;
  return true;
}

bool
download_client_impl::launch (split_job &job, std::size_t which,
                              const network_settings &settings,
                              const std::string &proxy)
{
  auto t = start_segment (job, which, settings, proxy);
  if (!t->easy)
    {
      fail_job (job, make_error (errc::network, "cannot create transfer"),
                false);
      return false;
    }
  auto *easy = t->easy;
  active.emplace (easy, std::move (t));
  return true;
}

void
download_client_impl::open_job (const download_task &task, std::size_t index,
                                unsigned attempt,
                                const network_settings &settings,
                                const std::string &proxy)
{
  auto job = std::make_unique<split_job> ();
  job->task = &task;
  job->index = index;
  job->attempt = attempt;
  job->url = task.urls.front ();
  auto size = static_cast<std::uint64_t> (task.size);
  result<void> r = ensure_dir (task.target.parent_path ());
  if (r)
    {
      job->temp = fs::temp_sibling (task.target);
      auto file
          = fs::native_file::open (job->temp, fs::native_file::mode::write);
      if (file)
        {
          job->file = std::move (*file);
          r = job->file.resize (size);
        }
      else
        r = std::move (file).err ();
    }
  if (!r)
    {
      (void)job->file.close ();
      if (!job->temp.empty ())
        (void)fs::remove_file (job->temp);
      push_completion (
          { index, attempt, job->url, std::move (r).err (), false, 0 });
      return;
    }
  job->segments.push_back (segment { 0, 0, size, 0, nullptr });
  auto &added = *jobs.emplace_back (std::move (job));
  launch (added, 0, settings, proxy);
}

void
download_client_impl::schedule_segments (const network_settings &settings,
                                         const std::string &proxy)
{
  std::vector<split_job *> all;
  for (auto &job : jobs)
    all.push_back (job.get ());
  for (auto *job : all)
    for (std::size_t i = 0; i < job->segments.size (); ++i)
      {
        if (active.size () >= options.concurrency)
          return;
        const auto &seg = job->segments[i];
        if (seg.active || seg.pos >= seg.end)
          continue;
        if (!launch (*job, i, settings, proxy))
          break;
      }
  all.clear ();
  for (auto &job : jobs)
    all.push_back (job.get ());
  auto budget = std::max (split_connections, options.concurrency / 2);
  for (auto *job : all)
    while (job->ranges && !job->no_ranges
           && job->connections < split_connections
           && active.size () < options.concurrency
           && job_connections (jobs) < budget)
      {
        std::size_t widest = job->segments.size ();
        std::uint64_t most = 0;
        for (std::size_t i = 0; i < job->segments.size (); ++i)
          {
            const auto &seg = job->segments[i];
            if (seg.end - seg.pos > most)
              {
                most = seg.end - seg.pos;
                widest = i;
              }
          }
        if (widest == job->segments.size () || most < split_piece * 2)
          break;
        auto &seg = job->segments[widest];
        auto cut = seg.pos + most / 2;
        segment half { cut, cut, seg.end, 0, nullptr };
        seg.end = cut;
        job->segments.push_back (half);
        if (!launch (*job, job->segments.size () - 1, settings, proxy))
          break;
      }
}

bool
download_client_impl::splittable (const transfer &t) const
{
  if (t.unsplittable || t.hedge || t.hedged || t.write_error || !t.easy)
    return false;
  if (t.job)
    return t.job->ranges && !t.job->no_ranges;
  return t.task->size >= 0 && !rangeless.contains (t.source);
}

split_job *
download_client_impl::adopt (transfer &t)
{
  auto size = static_cast<std::uint64_t> (t.task->size);
  auto job = std::make_unique<split_job> ();
  job->task = t.task;
  job->index = t.index;
  job->attempt = t.attempt;
  job->url = t.url;
  job->ranges = true;
  if (t.buffered)
    {
      result<void> r = ensure_dir (t.task->target.parent_path ());
      if (r)
        {
          job->temp = fs::temp_sibling (t.task->target);
          auto file = fs::native_file::open (job->temp,
                                             fs::native_file::mode::write);
          if (file)
            {
              job->file = std::move (*file);
              r = job->file.write_all (t.buffer.data (), t.buffer.size ());
              if (r)
                r = job->file.resize (size);
            }
          else
            r = std::move (file).err ();
        }
      if (!r)
        {
          (void)job->file.close ();
          if (!job->temp.empty ())
            (void)fs::remove_file (job->temp);
          return nullptr;
        }
      t.buffered = false;
      t.buffer = std::string ();
    }
  else
    {
      if (auto r = flush (t); !r)
        {
          t.write_error = std::move (r).err ();
          return nullptr;
        }
      if (auto r = t.file.resize (size); !r)
        return nullptr;
      job->temp = std::move (t.temp);
      job->file = std::move (t.file);
      t.temp.clear ();
    }
  t.hash_inline = false;
  t.job = job.get ();
  t.segment_index = 0;
  t.range_checked = true;
  t.response_size = size;
  job->segments.push_back (segment { 0, t.received, size, 0, &t });
  job->connections = 1;
  return jobs.emplace_back (std::move (job)).get ();
}

void
download_client_impl::gauge (std::chrono::steady_clock::time_point now)
{
  auto span = std::chrono::duration<double> (now - pulled_at).count ();
  if (span < 1.0)
    return;
  flow = (pulled - pulled_mark) / span;
  peak = std::max (peak, flow);
  pulled_mark = pulled;
  pulled_at = now;
}

bool
download_client_impl::stuck (const transfer &t,
                             std::chrono::steady_clock::time_point now) const
{
  if (t.hedge || t.hedged || t.write_error || !t.easy || left_of (t) == 0)
    return false;
  if (t.job)
    {
      const auto &seg = t.job->segments[t.segment_index];
      if (t.job->no_ranges || seg.restarts >= stall_restarts
          || (!t.job->ranges && seg.pos > seg.begin))
        return false;
    }
  if (std::chrono::duration<double> (now - t.started).count () < stall_after
      || (peak > 0 && flow * 2 >= peak))
    return false;
  double rate = t.received == 0 ? 0.0 : t.recent;
  return rate >= 0 && rate < stall_rate;
}

void
download_client_impl::restart (transfer &t, const network_settings &settings,
                               const std::string &proxy)
{
  auto &job = *t.job;
  auto which = t.segment_index;
  auto *easy = t.easy;
  curl_multi_remove_handle (multi, easy);
  release_easy (easy);
  t.easy = nullptr;
  auto &seg = job.segments[which];
  seg.active = nullptr;
  ++seg.restarts;
  --job.connections;
  if (auto r = flush (t); !r)
    {
      active.erase (easy);
      return fail_job (job, std::move (r).err (), false);
    }
  s_log.debug ("restarting {} from byte {}", path_to_utf8 (job.task->target),
               seg.pos);
  active.erase (easy);
  launch (job, which, settings, proxy);
}

bool
download_client_impl::race (transfer &slow, const network_settings &settings,
                            const std::string &proxy)
{
  const auto &urls = slow.task->urls;
  std::optional<std::size_t> other;
  for (std::size_t i = 0; i < urls.size () && !other; ++i)
    if (host_of (urls[i]) != slow.source && !host_penalized (urls[i]))
      other = i;
  for (std::size_t i = 0; i < urls.size () && !other; ++i)
    if (urls[i] == slow.url)
      other = i;
  slow.hedged = true;
  auto copy = start (*slow.task, slow.index, slow.attempt, settings, proxy,
                     other, true);
  if (!copy->easy)
    {
      discard (*copy);
      return false;
    }
  copy->hedge = true;
  s_log.debug ("racing {} on {}", path_to_utf8 (slow.task->target),
               copy->source);
  auto *easy = copy->easy;
  active.emplace (easy, std::move (copy));
  return true;
}

void
download_client_impl::rescue (const network_settings &settings,
                              const std::string &proxy,
                              std::chrono::steady_clock::time_point now)
{
  unsigned racing = 0;
  std::vector<CURL *> slow;
  for (auto &[easy, t] : active)
    {
      if (t->hedge)
        ++racing;
      else if (stuck (*t, now))
        slow.push_back (easy);
    }
  for (auto *easy : slow)
    {
      if (active.size () >= options.concurrency)
        return;
      auto it = active.find (easy);
      if (it == active.end ())
        continue;
      auto &t = *it->second;
      if (t.job)
        restart (t, settings, proxy);
      else if (racing < stall_races && race (t, settings, proxy))
        ++racing;
    }
}

void
download_client_impl::help (const network_settings &settings,
                            const std::string &proxy)
{
  auto now = std::chrono::steady_clock::now ();
  for (auto &[easy, t] : active)
    sample (*t, now);
  rescue (settings, proxy, now);
  while (active.size () < options.concurrency)
    {
      transfer *best = nullptr;
      std::uint64_t most = 0;
      for (auto &[easy, t] : active)
        {
          auto left = left_of (*t);
          if (left < help_piece * 2 || left <= most || !splittable (*t)
              || (t->job && t->job->connections >= help_connections))
            continue;
          auto elapsed
              = std::chrono::duration<double> (now - t->started).count ();
          if (elapsed < help_warmup || t->received == 0)
            continue;
          double rate = t->received / elapsed;
          if (t->recent >= 0)
            rate = std::min (rate, t->recent);
          if (rate > 0 && left / rate < help_seconds)
            continue;
          best = t.get ();
          most = left;
        }
      if (!best)
        return;
      auto *job = best->job ? best->job : adopt (*best);
      if (!job)
        {
          best->unsplittable = true;
          continue;
        }
      auto &seg = job->segments[best->segment_index];
      auto cut = seg.pos + (seg.end - seg.pos) / 2;
      segment half { cut, cut, seg.end, 0, nullptr };
      seg.end = cut;
      job->segments.push_back (half);
      s_log.debug ("helping {} from byte {}",
                   path_to_utf8 (job->task->target), cut);
      if (!launch (*job, job->segments.size () - 1, settings, proxy))
        return;
    }
}

}
