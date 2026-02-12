#include <csignal>
#include <cstdlib>
#include <iostream>

#include "dos/common/config.h"
#include "dos/common/logging.h"
#include "dos/server/node.h"

int main(int argc, char** argv) {
    // Block the shutdown signals before any thread exists so that they are only
    // ever delivered to sigwait below.
    sigset_t signals;
    sigemptyset(&signals);
    sigaddset(&signals, SIGINT);
    sigaddset(&signals, SIGTERM);
    pthread_sigmask(SIG_BLOCK, &signals, nullptr);

    if (const char* level = std::getenv("DOS_LOG_LEVEL"); level && std::string(level) == "debug") {
        dos::SetLogLevel(dos::LogLevel::kDebug);
    }

    auto config = dos::ParseNodeConfig(argc, argv);
    if (!config.ok()) {
        std::cerr << config.status().ToString() << '\n';
        return 2;
    }
    auto node = dos::Node::Start(std::move(config.value()));
    if (!node.ok()) {
        std::cerr << node.status().ToString() << '\n';
        return 1;
    }

    int received = 0;
    sigwait(&signals, &received);
    DOS_LOG(kInfo) << "shutting down";
    node.value()->Stop();
    return 0;
}
