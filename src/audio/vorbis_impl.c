// Einmalige Implementierung von stb_vorbis (kommt mit dem stb-Target aus cmake/Deps.cmake).
// Eigene C-Uebersetzungseinheit, damit die Warnungen der Fremdquelle nicht in unserem
// /W4-Build landen; die Deklarationen holt sich C++ ueber STB_VORBIS_HEADER_ONLY.
#if defined(_MSC_VER)
#pragma warning(push, 0)
#endif

#include <stb_vorbis.c>

#if defined(_MSC_VER)
#pragma warning(pop)
#endif
