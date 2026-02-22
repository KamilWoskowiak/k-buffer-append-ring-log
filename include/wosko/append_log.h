#include <array>
#include <atomic>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <gsl/util>
#include <type_traits>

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

  using iterator_id_type = std::uint64_t;

  // CAPACITY, BUFFER_COUNT, RESERVED_SLOTS must be greater than zero
  static_assert(CAPACITY > 0 && BUFFER_COUNT > 0 && RESERVED_SLOTS > 0);

  // Assert that our capacity is a power of two (for performance), might be removed
  static_assert(CAPACITY & static_cast<std::uint64_t>((CAPACITY - 1) == 0));

  // CAPACITY must be divisible by RESERVED_SLOTS
  static_assert(CAPACITY % RESERVED_SLOTS == 0);

  append_log() = default;
  ~append_log();

  append_log(const append_log&) = delete;
  auto operator=(const append_log&) -> append_log& = delete;

  append_log(append_log&&) noexcept;
  auto operator=(append_log&&) noexcept -> append_log&;

  [[nodiscard]]
  auto push_back(const value_type& entry) -> std::optional<iterator_id_type> {
    return emplace_back(entry);
  }

  [[nodiscard]]
  auto push_back(value_type&& entry) -> std::optional<iterator_id_type> {
    return emplace_back(std::move(entry));
  }

  template <typename... A>
  requires std::constructible_from<value_type, A...> && std::assignable_from<value_type&, value_type>
  auto emplace_back(A&&... args) -> std::optional<std::uint64_t> {
    static thread_local index_type current_buffer_cached{CAPACITY + 1};
    static thread_local index_type buf_offset{0};
    static thread_local index_type inserted_slots{0};
    bool new_buffer{false};

    if (current_buffer_cached != current_buffer_.load(std::memory_order_relaxed)) {
      auto [slot, new_buffer] = fetch_new_slots();
      current_buffer_cached = current_buffer_.load(std::memory_order_relaxed);
      buf_offset = slot;
      inserted_slots = 0;
    } else if (inserted_slots + 1 > RESERVED_SLOTS) {
      auto [slot, new_buffer] = fetch_new_slots();
      current_buffer_cached = current_buffer_.load(std::memory_order_relaxed);
      buf_offset = slot;
      inserted_slots = 0;
    }

    // TODO: add synch method to prevent iterator from going over before we fully construct

    const index_type insert = buf_offset + inserted_slots;
    bm_buffer_arr_[current_buffer_cached][insert] = value_type(std::forward<A>(args)...);

    // TODO: End synch here
    return new_buffer;
  }

  auto iterate(iterator_id_type id) -> ? {}

private:
  static constexpr std::uint64_t CACHE_LINE_SIZE = 64;

  using index_type = std::uint64_t;

  using buffer_type = std::array<value_type, CAPACITY>;

  struct buffer_manager_metadata {
    alignas(CACHE_LINE_SIZE) std::atomic<index_type> tail_reserve_{0};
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
