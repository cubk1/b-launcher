#include <core/base/thread_pool.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <deque>
#include <thread>
#include <vector>

namespace b_launcher_base
{

namespace
{
thread_local const void *t_current_pool = nullptr;
std::atomic<thread_pool *> s_shared_pool { nullptr };
std::atomic<thread_pool *> s_io_pool { nullptr };
}

struct thread_pool::impl
{
  struct worker_slot
  {
    std::thread thread;
    bool done = false;
  };

  static constexpr auto IDLE_TIMEOUT = std::chrono::seconds (15);

  std::mutex mutex;
  std::condition_variable cv;
  std::deque<std::function<void ()>> jobs;
  std::vector<std::unique_ptr<worker_slot>> workers;
  unsigned max_threads = 2;
  unsigned live_workers = 0;
  unsigned idle_workers = 0;
  bool stopping = false;

  void
  reap_locked (std::vector<std::unique_ptr<worker_slot>> &finished)
  {
    auto it = workers.begin ();
    while (it != workers.end ())
      {
        if ((*it)->done)
          {
            finished.push_back (std::move (*it));
            it = workers.erase (it);
          }
        else
          {
            ++it;
          }
      }
  }

  static void
  join_slots (std::vector<std::unique_ptr<worker_slot>> &finished)
  {
    for (auto &slot : finished)
      if (slot && slot->thread.joinable ())
        slot->thread.join ();
  }

  void
  run (worker_slot *self)
  {
    t_current_pool = this;
    std::unique_lock lock (mutex);
    for (;;)
      {
        if (jobs.empty ())
          {
            if (stopping)
              break;
            ++idle_workers;
            bool woken = cv.wait_for (
                lock, IDLE_TIMEOUT,
                [this] { return stopping || !jobs.empty (); });
            --idle_workers;
            if (jobs.empty ())
              {
                if (!woken || stopping)
                  break;
                continue;
              }
          }
        auto job = std::move (jobs.front ());
        jobs.pop_front ();
        lock.unlock ();
        job ();
        lock.lock ();
      }
    self->done = true;
    --live_workers;
  }
};

thread_pool::thread_pool (unsigned threads)
    : m_impl (std::make_unique<impl> ())
{
  if (threads == 0)
    threads = std::max (2u, std::thread::hardware_concurrency ());
  m_impl->max_threads = threads;
  m_impl->workers.reserve (threads);
}

thread_pool::~thread_pool ()
{
  std::vector<std::unique_ptr<impl::worker_slot>> all;
  {
    std::lock_guard lock (m_impl->mutex);
    m_impl->stopping = true;
    all.swap (m_impl->workers);
  }
  m_impl->cv.notify_all ();
  impl::join_slots (all);
}

void
thread_pool::post (std::function<void ()> job)
{
  std::vector<std::unique_ptr<impl::worker_slot>> finished;
  {
    std::lock_guard lock (m_impl->mutex);
    m_impl->reap_locked (finished);
    m_impl->jobs.push_back (std::move (job));
    if (m_impl->jobs.size () > m_impl->idle_workers
        && m_impl->live_workers < m_impl->max_threads)
      {
        auto slot = std::make_unique<impl::worker_slot> ();
        impl::worker_slot *raw = slot.get ();
        slot->thread = std::thread ([p = m_impl.get (), raw] { p->run (raw); });
        ++m_impl->live_workers;
        m_impl->workers.push_back (std::move (slot));
      }
  }
  m_impl->cv.notify_one ();
  impl::join_slots (finished);
}

void
thread_pool::trim_idle ()
{
  std::vector<std::unique_ptr<impl::worker_slot>> finished;
  {
    std::lock_guard lock (m_impl->mutex);
    m_impl->reap_locked (finished);
  }
  impl::join_slots (finished);
}

unsigned
thread_pool::size () const noexcept
{
  return m_impl->max_threads;
}

bool
thread_pool::in_worker () const noexcept
{
  return t_current_pool == m_impl.get ();
}

thread_pool &
thread_pool::shared ()
{
  static thread_pool *pool = [] {
    auto *p = new thread_pool ();
    s_shared_pool.store (p, std::memory_order_release);
    return p;
  } ();
  return *pool;
}

thread_pool &
thread_pool::io ()
{
  static thread_pool *pool = [] {
    auto *p = new thread_pool (
        std::clamp (std::thread::hardware_concurrency () * 2, 8u, 32u));
    s_io_pool.store (p, std::memory_order_release);
    return p;
  } ();
  return *pool;
}

void
thread_pool::trim_all_idle ()
{
  if (auto *p = s_shared_pool.load (std::memory_order_acquire))
    p->trim_idle ();
  if (auto *p = s_io_pool.load (std::memory_order_acquire))
    p->trim_idle ();
}

}
