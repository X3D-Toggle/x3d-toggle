#include "event_bus.hpp"

#include <algorithm>

namespace ui {

EventBus::SubscriptionId EventBus::subscribe(std::string action_filter,
                                             Handler handler) {
  if (!handler) {
    return 0;
  }
  std::lock_guard<std::mutex> lock(mutex_);
  const SubscriptionId id = next_id_++;
  entries_.push_back(Entry{id, std::move(action_filter), std::move(handler)});
  return id;
}

EventBus::SubscriptionId EventBus::subscribe_all(Handler handler) {
  return subscribe(std::string{}, std::move(handler));
}

bool EventBus::unsubscribe(SubscriptionId id) {
  if (id == 0) {
    return false;
  }
  std::lock_guard<std::mutex> lock(mutex_);
  const auto it = std::find_if(
      entries_.begin(), entries_.end(),
      [id](const Entry& entry) { return entry.id == id; });
  if (it == entries_.end()) {
    return false;
  }
  entries_.erase(it);
  return true;
}

void EventBus::emit(const UiEvent& event) const {
  std::vector<Handler> matched;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    matched.reserve(entries_.size());
    for (const auto& entry : entries_) {
      if (entry.action_filter.empty() ||
          entry.action_filter == event.action_id) {
        matched.push_back(entry.handler);
      }
    }
  }
  for (const auto& handler : matched) {
    if (handler) {
      handler(event);
    }
  }
}

void EventBus::clear() {
  std::lock_guard<std::mutex> lock(mutex_);
  entries_.clear();
}

std::size_t EventBus::subscription_count() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return entries_.size();
}

}  // namespace ui
