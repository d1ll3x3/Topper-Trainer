#pragma once
// Portabilidad al compilar con MinGW/clang desde Linux.
//
// GCC no tiene Structured Exception Handling (__try/__except/__finally). Con
// excepciones C++ el codigo compila igual; las lecturas y escrituras de memoria
// que protegen estos bloques ya se validan antes con VirtualQuery.
#if !defined(_MSC_VER)
#ifndef __try
#define __try try
#endif
#ifndef __except
#define __except(filter) catch (...)
#endif
#ifndef __finally
#define __finally catch (...)
#endif
#endif
