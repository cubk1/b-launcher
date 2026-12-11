#pragma once

#include <core/base/cancellation.hpp>
#include <core/base/error.hpp>
#include <core/base/fs.hpp>
#include <core/base/hash.hpp>
#include <core/base/log.hpp>
#include <core/base/progress.hpp>
#include <core/network/download_client.hpp>

#include "core/network/curl_global.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace b_launcher_base::net::detail
{

inline constexpr log::logger s_log ("download");
inline constexpr std::size_t staging_limit = 1u << 20;

struct download_client_impl;
struct split_job;

struct completion
{
  std::size_t index = 0;
  unsigned attempt = 0;
  std::string url;
  std::optional<error> failure;
  bool retryable = true;
  std::uint64_t bytes = 0;
};

struct transfer
{
  download_client_impl *owner = nullptr;
  const download_task *task = nullptr;
  std::size_t index = 0;
  unsigned attempt = 0;
  std::string url;
  std::string source;
  std::chrono::steady_clock::time_point started;
  bool hedge = false;
  bool hedged = false;
  CURL *easy = nullptr;
  bool buffered = false;
  bool hash_inline = false;
  std::string buffer;
  std::string staging;
  fs::native_file file;
  fs::path temp;
  sha1 hasher;
  std::optional<sha1_digest> digest;
  std::uint64_t received = 0;
  std::optional<error> write_error;
  char error_buffer[CURL_ERROR_SIZE] = {};
  split_job *job = nullptr;
  std::size_t segment_index = 0;
  std::uint64_t staged_at = 0;
  std::uint64_t requested_begin = 0;
  std::uint64_t requested_end = 0;
  std::uint64_t response_size = 0;
  std::string content_range;
  bool range_checked = false;
  bool range_ignored = false;
  bool reached_end = false;
  bool unsplittable = false;
  std::uint64_t sampled = 0;
  std::chrono::steady_clock::time_point sampled_at;
  double recent = -1;
};

struct segment
{
  std::uint64_t begin = 0;
  std::uint64_t pos = 0;
  std::uint64_t end = 0;
  unsigned attempt = 0;
  transfer *active = nullptr;
  unsigned restarts = 0;
};

struct split_job
{
  const download_task *task = nullptr;
  std::size_t index = 0;
  unsigned attempt = 0;
  fs::path temp;
  fs::native_file file;
  std::vector<segment> segments;
  unsigned connections = 0;
  bool ranges = false;
  bool no_ranges = false;
  std::string url;
};

struct source_stats
{
  std::uint64_t bytes = 0;
  double seconds = 0;
  std::uint32_t done = 0;
  std::uint32_t failed = 0;
};

struct download_client_impl
{
  download_options options;
  CURLM *multi = nullptr;
  std::vector<CURL *> idle;
  std::mutex run_mutex;

  progress_tracker *progress = nullptr;
  std::mutex completion_mutex;
  std::vector<completion> completions;
  std::atomic<std::size_t> io_outstanding { 0 };
  std::atomic<std::uint64_t> io_backlog { 0 };
  std::mutex dir_mutex;
  std::unordered_set<std::string> known_dirs;
  std::unordered_map<CURL *, std::unique_ptr<transfer>> active;
  std::vector<std::unique_ptr<split_job>> jobs;
  std::unordered_set<std::string> rangeless;
  std::uint64_t pulled = 0;
  std::uint64_t pulled_mark = 0;
  std::chrono::steady_clock::time_point pulled_at;
  double flow = 0;
  double peak = 0;

  std::mutex stats_mutex;
  std::unordered_map<std::string, source_stats> sources;
  std::uint64_t assignments = 0;

  explicit download_client_impl (download_options opts);
  ~download_client_impl ();

  static bool
  task_has_alternatives (const transfer &t)
  {
    return t.task->urls.size () > 1;
  }

  std::size_t
  max_attempts (const download_task &task) const
  {
    return std::max<std::size_t> (task.urls.size (), options.retries + 1);
  }

  double score (const source_stats &st) const;
  std::size_t choose_url (const download_task &task, unsigned attempt);
  void record (const transfer &t, bool success);
  result<void> ensure_dir (const fs::path &directory);
  void push_completion (completion done);
  CURL *acquire_easy ();
  void release_easy (CURL *easy);
  download_report run (std::span<const download_task> tasks,
                       progress_tracker *tracker, cancellation_token token);

  static std::size_t on_write (char *data, std::size_t size, std::size_t count,
                               void *user);
  static std::size_t on_header (char *data, std::size_t size,
                                std::size_t count, void *user);
  static result<void> flush (transfer &t);
  void configure (transfer &t, const network_settings &settings,
                  const std::string &proxy, bool multiplex);
  std::unique_ptr<transfer>
  start (const download_task &task, std::size_t index, unsigned attempt,
         const network_settings &settings, const std::string &proxy,
         std::optional<std::size_t> url_index = std::nullopt,
         bool fresh = false);
  void discard (transfer &t);
  void fail (transfer &t, error reason, bool retryable);
  std::optional<error> content_error (transfer &t);
  void finish_buffered (std::unique_ptr<transfer> t);
  void finish_streamed (std::unique_ptr<transfer> t);
  void on_done (std::unique_ptr<transfer> t, CURLcode code);

  std::size_t on_segment_write (transfer &t, const char *data, std::size_t n);
  std::unique_ptr<transfer> start_segment (split_job &job, std::size_t which,
                                           const network_settings &settings,
                                           const std::string &proxy);
  void drop_transfers (split_job &job);
  void remove_job (split_job &job);
  void fail_job (split_job &job, error reason, bool retryable);
  void finish_job (split_job &job);
  void on_segment_done (std::unique_ptr<transfer> t, CURLcode code);
  bool collapse (split_job &job);
  bool launch (split_job &job, std::size_t which,
               const network_settings &settings, const std::string &proxy);
  void open_job (const download_task &task, std::size_t index,
                 unsigned attempt, const network_settings &settings,
                 const std::string &proxy);
  void schedule_segments (const network_settings &settings,
                          const std::string &proxy);
  bool splittable (const transfer &t) const;
  split_job *adopt (transfer &t);
  void gauge (std::chrono::steady_clock::time_point now);
  bool stuck (const transfer &t,
              std::chrono::steady_clock::time_point now) const;
  void restart (transfer &t, const network_settings &settings,
                const std::string &proxy);
  bool race (transfer &slow, const network_settings &settings,
             const std::string &proxy);
  void rescue (const network_settings &settings, const std::string &proxy,
               std::chrono::steady_clock::time_point now);
  void help (const network_settings &settings, const std::string &proxy);
};

}
