#pragma once

#include <functional>
#include <mutex>
#include <vector>

/**
 * Minimal multicast delegate, the plain-C++ stand-in for
 * DECLARE_DYNAMIC_MULTICAST_DELEGATE.
 *
 * Emitters (e.g. the fan controller) broadcast events without knowing who listens;
 * listeners bind with Add(). Binding and broadcasting are thread-safe because the
 * fan controller broadcasts from its own control thread.
 *
 * @warning Handlers run on the broadcasting thread. UI handlers must marshal to the
 *          UI thread themselves (the application does this with PostMessage).
 * @see FNFC_FanController
 */
template <typename... ArgTypes>
class TNFC_MulticastDelegate {
public:
    /** Callable signature listeners bind. */
    using FHandler = std::function<void(ArgTypes...)>;

    /**
     * Binds a listener for the lifetime of this delegate.
     * @param Handler Called with the broadcast arguments on every Broadcast().
     */
    void Add(FHandler Handler) {
        std::lock_guard Lock(HandlerMutex);
        Handlers.push_back(std::move(Handler));
    }

    /**
     * Invokes every bound listener with the given arguments.
     * @param Args Event payload forwarded to each listener.
     */
    void Broadcast(ArgTypes... Args) const {
        // Copy under the lock so a handler that binds another handler cannot deadlock.
        std::vector<FHandler> HandlersCopy;
        {
            std::lock_guard Lock(HandlerMutex);
            HandlersCopy = Handlers;
        }
        for (const FHandler& Handler : HandlersCopy) {
            Handler(Args...);
        }
    }

private:
    /** Guards Handlers against concurrent Add/Broadcast from different threads. */
    mutable std::mutex HandlerMutex;

    /** Every bound listener, in binding order. */
    std::vector<FHandler> Handlers;
};
