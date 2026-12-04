#include <stdlib.h>

extern "C" {

void __cxa_pure_virtual(void) {
    exit(1);
}

void __cxa_deleted_virtual(void) {
    exit(1);
}
} // extern "C"