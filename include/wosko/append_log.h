#include <algorithm>
#include <array>
#include <atomic>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <gsl/util>
#include <optional>
#include <type_traits>
#include <utility>

template <typename T>
concept append_log_entry = std::is_object_v<T> && !std::is_const_v<T> && std::destructible<T>;

template <typename T, typename I>
concept append_log_identity_for = append_log_entry<T> && append_log_entry<I> && std::constructible_from<T, const I&>;

template <append_log_entry T, std::uint64_t C, std::uint64_t K, std::uint64_t R, typename I>
requires append_log_identity_for<T, I>
class append_log {
public:
  // Entry type being stored in the append log, which will later be returned by the iterator
  using value_type = T;

  // Capacity per buffer
  static constexpr std::uint64_t CAPACITY = C;

  // Number of buffers
  static constexpr std::uint64_t BUFFER_COUNT = K;

  // Number of slots reserved for a thread for appending
  static constexpr std::uint64_t RESERVED_SLOTS = R;

  // Entry used as a filler for parts of the buffer which do not get filled in time for flushing
  using identity_type = I;

  using index_type = std::uint64_t;

  using buffer_id_type = std::uint64_t;

  // CAPACITY, BUFFER_COUNT, RESERVED_SLOTS must be greater than zero
  static_assert(CAPACITY > 0 && BUFFER_COUNT > 0 && RESERVED_SLOTS > 0);

  // Assert that our capacity is a power of two (for performance), might be removed
  static_assert(CAPACITY & static_cast<std::uint64_t>((CAPACITY - 1) == 0));

  // CAPACITY must be divisible by RESERVED_SLOTS
  static_assert(CAPACITY % RESERVED_SLOTS == 0);

  append_log() = default;

  append_log(const append_log& other) = delete;
  auto operator=(const append_log& other) -> append_log& = delete;

  append_log(append_log&& other) noexcept
      : bm_metadata_arr_{}, bm_buffer_arr_{}, current_buffer_{other.current_buffer_.load(std::memory_order_relaxed)} {

    for (std::uint64_t i = 0; i < BUFFER_COUNT; ++i) {
      bm_metadata_arr_[i].tail_reserve_.store(other.bm_metadata_arr_[i].tail_reserve_.load(std::memory_order_relaxed),
                                              std::memory_order_relaxed);
      bm_metadata_arr_[i].state_.store(other.bm_metadata_arr_[i].state_.load(std::memory_order_relaxed),
                                       std::memory_order_relaxed);
    }
    for (std::uint64_t i = 0; i < BUFFER_COUNT; ++i) {
      bm_buffer_arr_[i] = std::move(other.bm_buffer_arr_[i]);
    }
    other.current_buffer_.store(0, std::memory_order_relaxed);
    for (std::uint64_t i = 0; i < BUFFER_COUNT; ++i) {
      other.bm_metadata_arr_[i].tail_reserve_.store(0, std::memory_order_relaxed);
      other.bm_metadata_arr_[i].state_.store(buffer_iter_state::ACTIVE, std::memory_order_relaxed);
    }
  }

  auto operator=(append_log&& other) noexcept -> append_log& {
    if (this == &other) {
      return *this;
    }
    current_buffer_.store(other.current_buffer_.load(std::memory_order_relaxed), std::memory_order_relaxed);
    for (std::uint64_t i = 0; i < BUFFER_COUNT; ++i) {
      bm_metadata_arr_[i].tail_reserve_.store(other.bm_metadata_arr_[i].tail_reserve_.load(std::memory_order_relaxed),
                                              std::memory_order_relaxed);
      bm_metadata_arr_[i].state_.store(other.bm_metadata_arr_[i].state_.load(std::memory_order_relaxed),
                                       std::memory_order_relaxed);
    }
    for (std::uint64_t i = 0; i < BUFFER_COUNT; ++i) {
      bm_buffer_arr_[i] = std::move(other.bm_buffer_arr_[i]);
    }
    other.current_buffer_.store(0, std::memory_order_relaxed);
    for (std::uint64_t i = 0; i < BUFFER_COUNT; ++i) {
      other.bm_metadata_arr_[i].tail_reserve_.store(0, std::memory_order_relaxed);
      other.bm_metadata_arr_[i].state_.store(buffer_iter_state::ACTIVE, std::memory_order_relaxed);
    }
    return *this;
  }

  ~append_log() = default;

  struct producer_ctx {
    index_type current_buffer_cached_{CAPACITY + 1};
    index_type buf_offset_{0};
    index_type inserted_slots_{0};
  };

  [[nodiscard]]
  auto push_back(producer_ctx& ctx, const value_type& entry) -> std::optional<buffer_id_type> {
    return emplace_back(ctx, entry);
  }

  [[nodiscard]]
  auto push_back(producer_ctx& ctx, value_type&& entry) -> std::optional<buffer_id_type> {
    return emplace_back(ctx, std::move(entry));
  }

  /// Insert arguments to construct value_type in the buffer in one of the k-buffers. Returns an optional buffer_id to
  /// which buffer needs to be emptied. Gauranteed to only return this id on one thread, whom is responsible for
  /// coordinating flushing via iterate(buffer_id, ...). Pass in a thread local producer_ctx in order to maintain
  /// reservations in the append log.
  template <typename... A>
  requires std::constructible_from<value_type, A...> && std::assignable_from<value_type&, value_type>
  [[nodiscard]]
  auto emplace_back(producer_ctx& ctx, A&&... args) -> std::optional<buffer_id_type> {
    index_type old_buffer_idx{CAPACITY + 1};
    bool new_buffer{false};

    const index_type current_buffer = current_buffer_.load(std::memory_order_relaxed);

    if (ctx.current_buffer_cached_ != current_buffer) {
      auto [slot, nb] = fetch_new_slots();
      new_buffer = nb;
      ctx.current_buffer_cached_ = current_buffer_.load(std::memory_order_relaxed);
      ctx.buf_offset_ = slot;
      ctx.inserted_slots_ = 0;
    } else if (ctx.inserted_slots_ + 1 > RESERVED_SLOTS) {
      old_buffer_idx = ctx.current_buffer_cached_;
      auto [slot, nb] = fetch_new_slots();
      new_buffer = nb;
      ctx.current_buffer_cached_ = current_buffer_.load(std::memory_order_relaxed);
      ctx.buf_offset_ = slot;
      ctx.inserted_slots_ = 0;
    }

    const index_type insert = ctx.buf_offset_ + ctx.inserted_slots_;
    bm_buffer_arr_[ctx.current_buffer_cached_][insert] = value_type(std::forward<A>(args)...);
    ++ctx.inserted_slots_;

    if (new_buffer && old_buffer_idx != CAPACITY + 1) {
      return old_buffer_idx;
    }
    return std::nullopt;
  }

  auto iterate(buffer_id_type id, std::uint64_t offset = 0) -> void {}

  auto finish_iterating(buffer_id_type id) -> void {}

private:
  static constexpr std::uint64_t CACHE_LINE_SIZE = 64;

  using buffer_type = std::array<value_type, CAPACITY>;

  enum class buffer_iter_state : uint8_t { ACTIVE, ITERATING };

  struct buffer_manager_metadata {
    alignas(CACHE_LINE_SIZE) std::atomic<index_type> tail_reserve_{0};
    alignas(CACHE_LINE_SIZE) std::atomic<buffer_iter_state> state_{buffer_iter_state::ACTIVE};
  };

  std::array<buffer_manager_metadata, BUFFER_COUNT> bm_metadata_arr_;

  std::array<buffer_type, BUFFER_COUNT> bm_buffer_arr_;

  std::atomic<index_type> current_buffer_;

  /// Returns the next allocated chunk for the specific thread to use via first. Second is used to denote whether after
  /// allocating this chunk, we need to clear this log, by returning the iterator.
  ///
  /// Therefore, since only one thread is told to return the append log, there is no contention on who gets the
  /// iterator. I.e., we can choose which thread will clear the log for the selected byffer
  auto fetch_new_slots() -> std::pair<index_type, bool> {
    // TODO
  }
};
