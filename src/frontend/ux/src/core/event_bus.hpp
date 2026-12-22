#pragma once

#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <variant>
#include <vector>

namespace ui {

using EventPayload = std::variant<std::monostate, std::string, bool, double>;

struct UiEvent {
  std::string node_id;
  std::string action_id;
  EventPayload payload{std::monostate{}};
};

class EventBus {
 public:
  using SubscriptionId = uint64_t;
  using Handler = std::function<void(const UiEvent&)>;

  EventBus() = default;
  EventBus(const EventBus&) = delete;
  EventBus& operator=(const EventBus&) = delete;

  SubscriptionId subscribe(std::string action_filter, Handler handler);
  SubscriptionId subscribe_all(Handler handler);
  bool unsubscribe(SubscriptionId id);
  void emit(const UiEvent& event) const;
  void clear();
  [[nodiscard]] std::size_t subscription_count() const;

 private:
  struct Entry {
    SubscriptionId id = 0;
    std::string action_filter;
    Handler handler;
  };

  mutable std::mutex mutex_;
  SubscriptionId next_id_ = 1;
  std::vector<Entry> entries_;
};

}  // namespace ui
