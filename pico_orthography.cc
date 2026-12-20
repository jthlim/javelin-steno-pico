//---------------------------------------------------------------------------

#include "javelin/orthography.h"
#include "pico_spinlock.h"

//---------------------------------------------------------------------------

#if USE_ORTHOGRAPHY_CACHE

void StenoCompiledOrthography::LockCache() { spinlock27->Lock(); }
void StenoCompiledOrthography::UnlockCache() { spinlock27->Unlock(); }

#endif

//---------------------------------------------------------------------------
