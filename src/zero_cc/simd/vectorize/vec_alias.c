/* Vectorizer: gather-versus-store aliasing check (split from opt_vectorize.c). */
#include "zero_cc/simd/vectorize/vec_alias.h"
#include "zero_cc/opt/opt_alias.h"

/* A vector loop gathers every lane before it stores any, so a gather is only
 * correct against stores that cannot alias it (scalar order would let a later
 * lane read an earlier lane's store). Without a runtime range check the loop
 * stays scalar unless TBAA proves the classes disjoint (int load vs float
 * store). */
bool vec_gather_aliases_store(unsigned gather_cls, unsigned store_cls) {
    for (int g = 0; g < 8; g++) {
        if (!(gather_cls & (1u << g))) continue;
        for (int s = 0; s < 8; s++)
            if ((store_cls & (1u << s)) &&
                zero_cc_tbaa_can_alias((TBAATypeClass)g, (TBAATypeClass)s))
                return true;
    }
    return false;
}
