#include <assert.h>
#include "token.h"

int main(void)
{
    const char line[] = "  other=input.delay=210 input.overlap=1\tinput.delay=210\n";
    assert(token(line, "input.delay=210"));
    assert(token(line, "input.overlap=1"));
    assert(token("input.delay=210", "input.delay=210"));
    assert(!token("xinput.delay=210 input.delay=2100\n", "input.delay=210"));
    assert(!token("input.delay=0\n", "input.delay=210"));
    assert(!token("\n", "input.delay=210"));
}
