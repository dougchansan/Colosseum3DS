#ifndef C3_TEST_AGENT_LINK_3DS_H
#define C3_TEST_AGENT_LINK_3DS_H
/* Host stand-in for the libctru pieces platform/3ds/agent_link.c uses; the
 * host's own BSD sockets carry the datagrams (tests/test_agent_link.c). */
#include <stdint.h>
typedef uint32_t u32;
typedef int32_t Result;
#define R_FAILED(res) ((Result)(res) < 0)
static inline Result socInit(u32 *buffer, u32 size) { (void)buffer; (void)size; return 0; }
static inline Result socExit(void) { return 0; }
#endif
