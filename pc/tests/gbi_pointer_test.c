#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#define TARGET_PC
#define F3DEX_GBI_2
#define _LANGUAGE_C
#include "PR/gbi.h"

static Gfx s_static_list[] = {
    { .words = { .w0 = 0x01000000u, .w1 = 0u, .address = (uintptr_t)0x123456789ABCULL } },
};

int main(void) {
    Gfx command;
    void* ordinary = malloc(64);
    void* aligned = ordinary ? (void*)(((uintptr_t)ordinary + 31u) & ~(uintptr_t)31u) : NULL;

    assert(sizeof(Gfx) == 16);
    assert(offsetof(Gwords, address) == 8);
    assert(ordinary != NULL);

    _GBI_SET_POINTER(&command, ordinary);
    assert(_GBI_GET_POINTER(&command) == (uintptr_t)ordinary);

    _GBI_SET_POINTER(&command, aligned);
    assert(_GBI_GET_POINTER(&command) == (uintptr_t)aligned);

    _GBI_SET_POINTER(&command, NULL);
    assert(_GBI_GET_POINTER(&command) == 0);

    uintptr_t high_address = (uintptr_t)0x123456789ABCULL;
    _GBI_SET_POINTER(&command, (void*)high_address);
    assert(_GBI_GET_POINTER(&command) == high_address);

    Gfx copied = command;
    assert(_GBI_GET_POINTER(&copied) == high_address);

    Gfx nested[2];
    _GBI_SET_POINTER(&nested[0], ordinary);
    _GBI_SET_POINTER(&nested[1], s_static_list);
    assert(_GBI_GET_POINTER(&nested[0]) == (uintptr_t)ordinary);
    assert(_GBI_GET_POINTER(&nested[1]) == (uintptr_t)s_static_list);
    assert(_GBI_GET_POINTER(&s_static_list[0]) == (uintptr_t)0x123456789ABCULL);

    command.words.address = 0;
    command.words.w1 = 0;
    assert(_GBI_GET_POINTER(&command) == 0);

    free(ordinary);
    puts("gbi_pointer_test: PASS");
    return 0;
}
