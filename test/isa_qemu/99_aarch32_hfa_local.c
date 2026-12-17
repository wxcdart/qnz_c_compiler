/* Sprint 678: multiword homogeneous locals once supplied payload bits as
 * an address to the AArch32 VFP argument marshaller (nightly #12/#21). */
#if defined(__arm__)
#include "../abi_interop/aarch32/hfa_local/callee.c"
#include "../abi_interop/aarch32/hfa_local/caller.c"
#else
int main(void) { return 0; }
#endif
