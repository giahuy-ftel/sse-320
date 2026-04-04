#if !defined(SEMIHOSTING) && !defined(ET_MODEL_PTE_ADDR)
#include <cstddef>
#include "model_pte.h"
extern "C" const size_t model_pte_size = sizeof(model_pte);
#endif
