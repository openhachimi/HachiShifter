#pragma once
#include <juce_core/juce_core.h>
#include <deque>
#include <mutex>
#include <atomic>
#include <thread>

namespace hachi::backend
{
// A private, windowless stdio connection. Only the worker touches the pipes.
// The editor drains complete messages on its message thread.
class CodexChatTransport final
{
public:
    CodexChatTransport();
    ~CodexChatTransport();
    void send(const juce::var& packet);
    bool receive(juce::var& packet);
    enum State { active, notFound, launchFailed, disconnected };
    std::atomic<State> state { active };
private:
    std::mutex mutex;
    std::deque<juce::var> input, output;
    void run(std::stop_token);
    std::jthread worker;
};
}
