#include <cstdlib>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <vector>

#include "dos/client/client.h"

namespace {

int Usage() {
    std::cerr << "usage: dosctl [--servers=host:port,...] [--consistency=one|quorum|all] <command>\n"
                 "  put <key> <file>     upload a file ('-' reads stdin)\n"
                 "  get <key> [file]     download to a file or stdout\n"
                 "  head <key>           show object metadata\n"
                 "  delete <key>         delete an object\n"
                 "  status               show cluster membership\n";
    return 2;
}

int Fail(const dos::Status& status) {
    std::cerr << status.ToString() << '\n';
    return 1;
}

std::vector<std::string> Split(const std::string& text) {
    std::vector<std::string> parts;
    size_t start = 0;
    while (start < text.size()) {
        size_t end = text.find(',', start);
        if (end == std::string::npos) end = text.size();
        if (end > start) parts.push_back(text.substr(start, end - start));
        start = end + 1;
    }
    return parts;
}

}  // namespace

int main(int argc, char** argv) {
    const char* env = std::getenv("DOS_SERVERS");
    std::string servers = env ? env : "localhost:7001";
    auto level = dos::v1::CONSISTENCY_DEFAULT;

    std::vector<std::string> args;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg.rfind("--servers=", 0) == 0) {
            servers = arg.substr(10);
        } else if (arg == "--consistency=one") {
            level = dos::v1::CONSISTENCY_ONE;
        } else if (arg == "--consistency=quorum") {
            level = dos::v1::CONSISTENCY_QUORUM;
        } else if (arg == "--consistency=all") {
            level = dos::v1::CONSISTENCY_ALL;
        } else if (arg.rfind("--", 0) == 0) {
            return Usage();
        } else {
            args.push_back(arg);
        }
    }
    if (args.empty()) return Usage();

    dos::Client client(Split(servers));
    const std::string& command = args[0];

    if (command == "put" && args.size() == 3) {
        std::ifstream file;
        if (args[2] != "-") {
            file.open(args[2], std::ios::binary);
            if (!file) return Fail(dos::Status::IOError("cannot open " + args[2]));
        }
        std::istream& in = args[2] == "-" ? std::cin : file;
        const std::string data((std::istreambuf_iterator<char>(in)),
                               std::istreambuf_iterator<char>());
        const auto reply = client.Put(args[1], data, "application/octet-stream", level);
        if (!reply.ok()) return Fail(reply.status());
        std::cout << "stored " << data.size() << " bytes on " << reply.value().replicas_acked()
                  << " replicas, version " << reply.value().meta().version() << '\n';
        return 0;
    }
    if (command == "get" && (args.size() == 2 || args.size() == 3)) {
        const auto data = client.Get(args[1], level);
        if (!data.ok()) return Fail(data.status());
        if (args.size() == 2) {
            std::cout.write(data.value().data(),
                            static_cast<std::streamsize>(data.value().size()));
            return 0;
        }
        std::ofstream out(args[2], std::ios::binary | std::ios::trunc);
        out.write(data.value().data(), static_cast<std::streamsize>(data.value().size()));
        if (!out) return Fail(dos::Status::IOError("cannot write " + args[2]));
        return 0;
    }
    if (command == "head" && args.size() == 2) {
        const auto meta = client.Head(args[1], level);
        if (!meta.ok()) return Fail(meta.status());
        std::cout << "key:     " << meta.value().key() << '\n'
                  << "size:    " << meta.value().size() << '\n'
                  << "version: " << meta.value().version() << '\n'
                  << "crc32c:  " << std::hex << meta.value().crc32c() << '\n';
        return 0;
    }
    if (command == "delete" && args.size() == 2) {
        const auto status = client.Delete(args[1], level);
        if (!status.ok()) return Fail(status);
        std::cout << "deleted " << args[1] << '\n';
        return 0;
    }
    if (command == "status" && args.size() == 1) {
        const auto reply = client.ClusterStatus();
        if (!reply.ok()) return Fail(reply.status());
        std::cout << "answered by " << reply.value().node_id() << ", "
                  << reply.value().pending_hints() << " pending hints\n";
        for (const auto& member : reply.value().members()) {
            std::cout << "  " << member.id() << "  " << member.address() << "  " << member.state()
                      << '\n';
        }
        return 0;
    }
    return Usage();
}
