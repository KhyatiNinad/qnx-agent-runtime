// Privilege-drop & credential isolation verification.
// QNX is a descriptor only. Not affiliated with BlackBerry/QNX.

#include "runtime_ipc.h"

#include <cstdlib>
#include <iostream>
#include <unistd.h>

#define CHECK(c) do { if (!(c)) { std::cerr << "FAIL " << __FILE__ << ":" << __LINE__ << ": " #c "\n"; return 1; } } while (0)

int main() {
    // Reject dropping privileges to root UID 0 when configured via env
    ::setenv("QNX_DROP_UID", "0", 1);
    ::setenv("QNX_DROP_GID", "0", 1);
    const bool ok = runtime_ipc::drop_privileges_if_configured(true);
    if (::geteuid() == 0) {
        CHECK(!ok);
    } else {
        CHECK(ok);
    }
    ::unsetenv("QNX_DROP_UID");
    ::unsetenv("QNX_DROP_GID");

    std::cout << "[test_isolation] PASSED\n";
    return 0;
}
