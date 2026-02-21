#include <concepts>
#include <cstddef>
#include <cstdint>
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

  // CAPACITY, BUFFER_COUNT, RESERVED_SLOTS must be greater than zero
  static_assert(CAPACITY > 0 && BUFFER_COUNT > 0 && RESERVED_SLOTS > 0);

  // CAPACITY must be divisible by RESERVED_SLOTS
  static_assert(CAPACITY % RESERVED_SLOTS == 0);

  append_log() = default;
  ~append_log();

  append_log(const append_log&) = delete;
  auto operator=(const append_log&) -> append_log& = delete;

  append_log(append_log&&) noexcept;
  auto operator=(append_log&&) noexcept -> append_log&;

  auto push_back(const value_type& entry) -> bool;

  auto push_back(value_type&& entry) -> bool;

  template <class... A>
  requires std::constructible_from<value_type, A...>
  auto emplace_back(A&&... args) -> bool;

private:
};
