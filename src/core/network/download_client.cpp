#include <core/base/format.hpp>
#include <core/base/fs.hpp>
#include <core/base/hash.hpp>
#include <core/base/strings.hpp>
#include <core/network/download_client.hpp>

#include "core/network/download_client_impl.hpp"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

namespace b_launcher_base::net
{

namespace
{

constexpr std::uint64_t io_backlog_limit = 32u << 20;
constexpr std::uint64_t mix_overhead = 64u << 10;
constexpr std::int64_t split_threshold = 5 << 20;

std::mutex claims_mutex;
std::unordered_set<std::string> claims;

std::string
claim_key (const std::filesystem::path &target)
{
  return to_lower (path_to_utf8 (target.lexically_normal ()));
}

bool
try_claim (const std::string &key)
{
  std::lock_guard lock (claims_mutex);
  return claims.insert (key).second;
}

void
release_claim (const std::string &key)
{
  std::lock_guard lock (claims_mutex);
  claims.erase (key);
}

bool
already_there (const download_task &task)
{
  auto st = fs::stat (task.target);
  if (!st.exists || st.is_directory)
    return false;
  if (task.size >= 0 && static_cast<std::int64_t> (st.size) != task.size)
    return false;
  if (task.sha1)
    {
      auto digest = sha1_file (task.target);
      return digest && *digest == *task.sha1;
    }
  return task.size >= 0;
}

}

namespace detail
{

download_client_impl::download_client_impl (download_options opts)
    : options (opts)
{
  ensure_curl ();
  auto *info = curl_version_info (CURLVERSION_NOW);
  if (!(info->features & CURL_VERSION_HTTP2))
    options.http2 = false;
  multi = curl_multi_init ();
  curl_multi_setopt (multi, CURLMOPT_MAX_TOTAL_CONNECTIONS,
                     static_cast<long> (options.concurrency * 2));
  curl_multi_setopt (multi, CURLMOPT_MAXCONNECTS,
                     static_cast<long> (options.concurrency * 4));
  if (options.per_host)
    curl_multi_setopt (multi, CURLMOPT_MAX_HOST_CONNECTIONS,
                       static_cast<long> (options.per_host));
  curl_multi_setopt (multi, CURLMOPT_PIPELINING,
                     options.http2 ? CURLPIPE_MULTIPLEX : CURLPIPE_NOTHING);
}

download_client_impl::~download_client_impl ()
{
  for (auto *easy : idle)
    curl_easy_cleanup (easy);
  curl_multi_cleanup (multi);
}

double
download_client_impl::score (const source_stats &st) const
{
  double speed = st.seconds > 0 ? st.bytes / st.seconds : 0;
  double reliability = (st.done + 1.0) / (st.done + st.failed * 3.0 + 1.0);
  return (speed + 1) * reliability;
}

std::size_t
download_client_impl::choose_url (const download_task &task, unsigned attempt)
{
  auto count = task.urls.size ();
  std::vector<std::size_t> healthy;
  for (std::size_t k = 0; k < count; ++k)
    {
      auto candidate = (attempt + k) % count;
      if (!host_penalized (task.urls[candidate]))
        healthy.push_back (candidate);
    }
  if (healthy.empty ())
    return attempt % count;
  if (!options.adaptive_sources || attempt > 0 || healthy.size () == 1)
    return healthy.front ();
  std::lock_guard lock (stats_mutex);
  auto turn = assignments++;
  auto stats_of = [&] (std::size_t i) -> source_stats & {
    return sources[host_of (task.urls[i])];
  };
  auto preferred = healthy.front ();
  std::size_t least = healthy[1];
  for (auto i : healthy)
    if (i != preferred && stats_of (i).done < stats_of (least).done)
      least = i;
  bool exploring = false;
  for (auto i : healthy)
    if (stats_of (i).done < 4)
      exploring = true;
  if (exploring)
    return turn % 4 == 3 ? least : preferred;
  std::sort (healthy.begin (), healthy.end (), [&] (auto a, auto b) {
    return score (stats_of (a)) > score (stats_of (b));
  });
  auto best = score (stats_of (healthy[0]));
  auto second = score (stats_of (healthy[1]));
  auto period = second * 2 < best ? 16u : 4u;
  if (turn % period == period - 1)
    return healthy[1];
  return healthy.front ();
}

void
download_client_impl::record (const transfer &t, bool success)
{
  std::lock_guard lock (stats_mutex);
  auto &st = sources[t.source];
  if (!success)
    {
      ++st.failed;
      return;
    }
  ++st.done;
  st.bytes += t.received;
  st.seconds += std::chrono::duration<double> (
                    std::chrono::steady_clock::now () - t.started)
                    .count ();
}

result<void>
download_client_impl::ensure_dir (const fs::path &directory)
{
  std::string utf8 = path_to_utf8 (directory);
  {
    std::lock_guard lock (dir_mutex);
    if (known_dirs.contains (utf8))
      return ok ();
  }
  BLB_TRY (fs::create_directories (directory));
  std::lock_guard lock (dir_mutex);
  known_dirs.insert (std::move (utf8));
  return ok ();
}

void
download_client_impl::push_completion (completion done)
{
  {
    std::lock_guard lock (completion_mutex);
    completions.push_back (std::move (done));
  }
  curl_multi_wakeup (multi);
}

CURL *
download_client_impl::acquire_easy ()
{
  if (!idle.empty ())
    {
      auto *easy = idle.back ();
      idle.pop_back ();
      curl_easy_reset (easy);
      return easy;
    }
  return curl_easy_init ();
}

void
download_client_impl::release_easy (CURL *easy)
{
  if (!easy)
    return;
  curl_easy_setopt (easy, CURLOPT_ERRORBUFFER, nullptr);
  curl_easy_setopt (easy, CURLOPT_PRIVATE, nullptr);
  curl_easy_setopt (easy, CURLOPT_WRITEDATA, nullptr);
  curl_easy_setopt (easy, CURLOPT_HEADERDATA, nullptr);
  idle.push_back (easy);
}

download_report
download_client_impl::run (std::span<const download_task> tasks,
                           progress_tracker *tracker, cancellation_token token)
{
  std::lock_guard run_lock (run_mutex);
  known_dirs.clear ();
  auto started = std::chrono::steady_clock::now ();
  progress = tracker;
  download_report report;
  report.total = tasks.size ();
  auto settings = get_network_settings ();
  auto proxy = proxy_for (settings);

  std::deque<std::pair<std::size_t, unsigned>> pending;
  std::vector<std::size_t> order;
  for (std::size_t i = 0; i < tasks.size (); ++i)
    {
      if (tasks[i].urls.empty ())
        {
          report.failures.push_back (
              { i, {}, make_error (errc::invalid_argument, "no url") });
          continue;
        }
      order.push_back (i);
      if (progress)
        progress->add_total (tasks[i].size > 0
                                 ? static_cast<std::uint64_t> (tasks[i].size)
                                 : 0,
                             1);
    }
  std::stable_sort (order.begin (), order.end (), [&] (auto a, auto b) {
    return tasks[a].size > tasks[b].size;
  });
  auto cost = [&] (std::size_t i) {
    return static_cast<std::uint64_t> (
               std::max<std::int64_t> (tasks[i].size, 0))
           + mix_overhead;
  };
  std::uint64_t front = 0;
  std::uint64_t back = 0;
  for (std::size_t lo = 0, hi = order.size (); lo < hi;)
    {
      if (front <= back)
        {
          front += cost (order[lo]);
          pending.emplace_back (order[lo++], 0);
        }
      else
        {
          back += cost (order[hi - 1]);
          pending.emplace_back (order[--hi], 0);
        }
    }

  auto wake = token.on_cancel ([this] { curl_multi_wakeup (multi); });
  active.clear ();
  jobs.clear ();
  pulled = 0;
  pulled_mark = 0;
  pulled_at = started;
  flow = 0;
  peak = 0;
  bool cancelled = false;
  std::vector<std::string> keys (tasks.size ());
  std::vector<bool> owned (tasks.size (), false);
  std::deque<std::pair<std::size_t, unsigned>> waiting;
  auto claim = [&] (std::size_t index) {
    if (owned[index])
      return true;
    if (keys[index].empty ())
      keys[index] = claim_key (tasks[index].target);
    owned[index] = try_claim (keys[index]);
    return static_cast<bool> (owned[index]);
  };
  auto release = [&] (std::size_t index) {
    if (owned[index])
      release_claim (keys[index]);
    owned[index] = false;
  };

  for (;;)
    {
      std::vector<completion> done;
      {
        std::lock_guard lock (completion_mutex);
        done.swap (completions);
      }
      for (auto &c : done)
        {
          const auto &task = tasks[c.index];
          if (!c.failure)
            {
              release (c.index);
              ++report.succeeded;
              report.bytes += c.bytes;
              if (progress)
                {
                  if (task.size < 0)
                    progress->add_total (c.bytes, 0);
                  progress->item_done ();
                }
              continue;
            }
          if (!cancelled && c.retryable && c.attempt + 1 < max_attempts (task)
              && c.failure->code != errc::cancelled)
            {
              s_log.debug ("retry {} after: {}", path_to_utf8 (task.target),
                           c.failure->message);
              pending.emplace_back (c.index, c.attempt + 1);
              continue;
            }
          s_log.warn ("download failed {}: {}", path_to_utf8 (task.target),
                      c.failure->to_string ());
          release (c.index);
          report.failures.push_back (
              { c.index, std::move (c.url), std::move (*c.failure) });
        }

      if (!cancelled && token.is_cancelled ())
        {
          cancelled = true;
          std::unordered_set<std::size_t> reported;
          for (auto &[easy, t] : active)
            {
              curl_multi_remove_handle (multi, easy);
              release_easy (easy);
              if (t->job)
                continue;
              discard (*t);
              if (reported.insert (t->index).second)
                report.failures.push_back (
                    { t->index, t->url,
                      make_error (errc::cancelled, "cancelled") });
            }
          active.clear ();
          for (auto &job : jobs)
            {
              (void)job->file.close ();
              (void)fs::remove_file (job->temp);
              report.failures.push_back (
                  { job->index, job->url,
                    make_error (errc::cancelled, "cancelled") });
            }
          jobs.clear ();
          for (auto &[index, attempt] : pending)
            report.failures.push_back (
                { index, {}, make_error (errc::cancelled, "cancelled") });
          pending.clear ();
          for (auto &[index, attempt] : waiting)
            report.failures.push_back (
                { index, {}, make_error (errc::cancelled, "cancelled") });
          waiting.clear ();
        }

      for (std::size_t n = waiting.size (); !cancelled && n > 0; --n)
        {
          auto entry = waiting.front ();
          waiting.pop_front ();
          if (!claim (entry.first))
            {
              waiting.push_back (entry);
              continue;
            }
          const auto &task = tasks[entry.first];
          if (!already_there (task))
            {
              pending.push_front (entry);
              continue;
            }
          release (entry.first);
          ++report.succeeded;
          if (progress)
            {
              if (task.size > 0)
                progress->add_done (static_cast<std::uint64_t> (task.size));
              progress->item_done ();
            }
        }

      bool backlogged = io_backlog.load () >= io_backlog_limit;
      gauge (std::chrono::steady_clock::now ());

      if (!cancelled && !backlogged)
        schedule_segments (settings, proxy);

      while (!cancelled && !backlogged && active.size () < options.concurrency
             && !pending.empty ())
        {
          auto [index, attempt] = pending.front ();
          pending.pop_front ();
          if (!claim (index))
            {
              waiting.emplace_back (index, attempt);
              continue;
            }
          if (tasks[index].size >= split_threshold)
            {
              open_job (tasks[index], index, attempt, settings, proxy);
              continue;
            }
          auto t = start (tasks[index], index, attempt, settings, proxy);
          if (!t->easy)
            {
              auto reason = t->write_error
                                ? std::move (*t->write_error)
                                : make_error (errc::network,
                                              "cannot create transfer");
              fail (*t, std::move (reason), false);
              continue;
            }
          auto *easy = t->easy;
          active.emplace (easy, std::move (t));
        }

      if (!cancelled && !backlogged && pending.empty () && waiting.empty ())
        help (settings, proxy);

      if (options.adaptive_sources && !cancelled && !backlogged
          && pending.empty () && !active.empty ()
          && active.size () < options.concurrency)
        {
          auto now = std::chrono::steady_clock::now ();
          std::vector<transfer *> candidates;
          for (auto &[easy, t] : active)
            {
              if (t->job || t->hedge || t->hedged || t->task->urls.size () < 2)
                continue;
              auto elapsed
                  = std::chrono::duration<double> (now - t->started).count ();
              if (elapsed < 2.0)
                continue;
              double rate = t->received / elapsed;
              double remaining
                  = t->task->size > 0 && rate > 0
                        ? (t->task->size - static_cast<double> (t->received))
                              / rate
                        : 1e9;
              if (remaining >= 2.0)
                candidates.push_back (t.get ());
            }
          for (auto *slow : candidates)
            {
              if (active.size () >= options.concurrency)
                break;
              std::optional<std::size_t> other;
              const auto &urls = slow->task->urls;
              for (std::size_t i = 0; i < urls.size () && !other; ++i)
                if (host_of (urls[i]) != slow->source
                    && !host_penalized (urls[i]))
                  other = i;
              if (!other)
                continue;
              slow->hedged = true;
              auto hedge = start (*slow->task, slow->index, slow->attempt,
                                  settings, proxy, other);
              if (!hedge->easy)
                {
                  discard (*hedge);
                  continue;
                }
              hedge->hedge = true;
              s_log.debug ("hedging {} on {}",
                           path_to_utf8 (slow->task->target), hedge->source);
              auto *easy = hedge->easy;
              active.emplace (easy, std::move (hedge));
            }
        }

      if (active.empty () && pending.empty () && jobs.empty ()
          && waiting.empty () && io_outstanding.load () == 0)
        {
          std::lock_guard lock (completion_mutex);
          if (completions.empty ())
            break;
          continue;
        }

      int running = 0;
      curl_multi_perform (multi, &running);
      int queued = 0;
      while (auto *msg = curl_multi_info_read (multi, &queued))
        {
          if (msg->msg != CURLMSG_DONE)
            continue;
          auto it = active.find (msg->easy_handle);
          if (it == active.end ())
            continue;
          auto t = std::move (it->second);
          active.erase (it);
          auto code = msg->data.result;
          if (t->job)
            {
              on_segment_done (std::move (t), code);
              continue;
            }
          std::vector<CURL *> siblings;
          for (auto &[easy, other] : active)
            if (other->index == t->index)
              siblings.push_back (easy);
          if (!siblings.empty () && (code != CURLE_OK || content_error (*t)))
            {
              record (*t, false);
              curl_multi_remove_handle (multi, t->easy);
              release_easy (t->easy);
              t->easy = nullptr;
              discard (*t);
              continue;
            }
          for (auto *easy : siblings)
            {
              auto sibling = active.find (easy);
              curl_multi_remove_handle (multi, easy);
              release_easy (easy);
              sibling->second->easy = nullptr;
              discard (*sibling->second);
              active.erase (sibling);
            }
          on_done (std::move (t), code);
        }
      if (progress)
        progress->report ();
      curl_multi_poll (
          multi, nullptr, 0,
          active.empty () && !backlogged && waiting.empty () ? 5 : 100,
          nullptr);
    }

  for (std::size_t i = 0; i < tasks.size (); ++i)
    release (i);
  progress = nullptr;
  report.elapsed = std::chrono::duration_cast<std::chrono::milliseconds> (
      std::chrono::steady_clock::now () - started);
  if (tracker)
    tracker->report (true);
  s_log.info ("downloaded {}/{} files, {} bytes in {} ms", report.succeeded,
              report.total, report.bytes, report.elapsed.count ());
  {
    std::lock_guard lock (stats_mutex);
    for (const auto &[host, st] : sources)
      if (st.done || st.failed)
        s_log.debug ("source {}: {} ok, {} failed, {:.2f} MB/s per transfer",
                     host, st.done, st.failed,
                     st.seconds > 0 ? st.bytes / st.seconds / 1048576.0 : 0.0);
  }
  return report;
}

}

struct download_client::impl : detail::download_client_impl
{
  using download_client_impl::download_client_impl;
};

result<void>
download_report::to_result () const
{
  if (failures.empty ())
    return b_launcher_base::ok ();
  for (const auto &f : failures)
    if (f.reason.code == errc::cancelled)
      return f.reason;
  const auto &first = failures.front ();
  return make_error (first.reason.code,
                     sformat ("{} of {} downloads failed, first: {}",
                              failures.size (), total, first.reason.message));
}

download_client::download_client (download_options options)
    : m_impl (std::make_unique<impl> (options))
{
}

download_client::~download_client () = default;

download_report
download_client::run (std::span<const download_task> tasks,
                      progress_tracker *progress, cancellation_token token)
{
  return m_impl->run (tasks, progress, token);
}

const download_options &
download_client::options () const noexcept
{
  return m_impl->options;
}

}
