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

template <append_log_entry T, std::uint64_t C, std::uint64_t K, std::uint64_t R>
class append_log {
public:
  // Entry type being stored in the append log, which will later be returned by the iterator
  using value_type = T;

  // Capacity per buffer
  static constexpr std::uint64_t CAPACITY = C;

  // Number of buffers
  static constexpr std::uint64_t BUFFER_COUNT = K;

  using buffer_id_type = std::uint64_t;

  // CAPACITY, BUFFER_COUNT must be greater than zero
  static_assert(CAPACITY > 0 && BUFFER_COUNT > 0);

  // Assert that our capacity is a power of two (for performance), might be removed
  static_assert(CAPACITY & static_cast<std::uint64_t>((CAPACITY - 1) == 0));

  append_log() = default;

  append_log(const append_log& other) = delete;
  auto operator=(const append_log& other) -> append_log& = delete;

  append_log(append_log&& other) noexcept :, , current_buffer_{other.current_buffer_.load(std::memory_order_relaxed)} {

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

  [[nodiscard]]
  auto push_back(const value_type& entry) -> std::optional<buffer_id_type> {
    return emplace_back(entry);
  }

  [[nodiscard]]
  auto push_back(value_type&& entry) -> std::optional<buffer_id_type> {
    return emplace_back(std::move(entry));
  }

  /// Insert arguments to construct value_type in the buffer in one of the k-buffers. Returns an optional buffer_id to
  /// which buffer needs to be emptied. Gauranteed to only return this id on one thread, whom is responsible for
  /// coordinating flushing via iterate(buffer_id, ...).
  template <typename... A>
  requires std::constructible_from<value_type, A...> && std::assignable_from<value_type&, value_type>
  auto emplace_back(A&&... args) -> std::optional<buffer_id_type> {
    index_type buffer_idx = current_buffer_.load(std::memory_order_relaxed);
    auto [slot, new_buffer] = fetch_new_slot();
    bm_buffer_arr_[buffer_idx][slot] = value_type(std::forward<A>(args)...);
    bm_metadata_arr_[buffer_idx].inserting_.fetch_sub(1, std::memory_order_relaxed);
    if (new_buffer) {
      return buffer_idx;
    }
    return std::nullopt;
  }

  auto iterate(buffer_id_type id, std::uint64_t offset = 0) -> void {}

  auto finish_iterating(buffer_id_type id) -> void {}

private:
  static constexpr std::uint64_t CACHE_LINE_SIZE = 64;

  using index_type = std::uint64_t;

  using buffer_type = std::array<value_type, CAPACITY>;

  enum class buffer_iter_state : uint8_t { ACTIVE, ITERATING, FULL };

  struct buffer_manager_metadata {
    alignas(CACHE_LINE_SIZE) std::atomic<index_type> tail_{0};
    alignas(CACHE_LINE_SIZE) std::atomic<index_type> inserting_{0};
    alignas(CACHE_LINE_SIZE) std::atomic<buffer_iter_state> state_{buffer_iter_state::ACTIVE};
  };

  std::array<buffer_manager_metadata, BUFFER_COUNT> bm_metadata_arr_{};

  std::array<buffer_type, BUFFER_COUNT> bm_buffer_arr_{};

  std::atomic<index_type> current_buffer_;

  index_type current_buffer_cached_;

  /// Returns the next allocated chunk for the specific thread to use via first. Second is used to denote whether after
  /// allocating this chunk, we need to clear this log, by returning the iterator.
  ///
  /// Therefore, since only one thread is told to return the append log, there is no contention on who gets the
  /// iterator. I.e., we can choose which thread will clear the log for the selected byffer
  auto fetch_new_slot() -> std::pair<index_type, bool> {
    // TODO
  }
};
