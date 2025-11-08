#include "dos/common/status.h"

namespace dos {

const char* CodeName(Code code) {
    switch (code) {
        case Code::kOk:
            return "OK";
        case Code::kNotFound:
            return "NOT_FOUND";
        case Code::kCorruption:
            return "CORRUPTION";
        case Code::kIOError:
            return "IO_ERROR";
        case Code::kInvalidArgument:
            return "INVALID_ARGUMENT";
        case Code::kUnavailable:
            return "UNAVAILABLE";
        case Code::kResourceExhausted:
            return "RESOURCE_EXHAUSTED";
    }
    return "UNKNOWN";
}

}  // namespace dos
