#include "boot_info.hpp"
#include "core/microkernel.hpp"

extern "C" void kernel_main(const hudson::BootInfo* info) {
    hudson::microkernel::start(info);
}
