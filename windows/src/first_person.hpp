#pragma once

// La vista en primera persona de larp (clave first_person en data/<id>/settings.ini).
//
// larp la aplica al momento: su fila del menu F10 y la tecla F7 llaman a
// larp_hle::firstperson::set(), que su hook del selector de camara mantiene
// cada fotograma, y ademas guardan el archivo. Por eso aqui mando F7 (el
// camino probado de larp) y leo el estado del propio archivo, que larp
// reescribe en cada cambio.

#include <string>

namespace first_person {

enum class State {
    Unknown,
    Off,
    On,
};

// Existe el archivo de ajustes de esta build?
bool available() noexcept;

// Estado actual (cacheado ~200 ms).
State state() noexcept;

// Manda F7 a larp; larp cambia la vista y guarda el archivo.
bool toggle() noexcept;

// El archivo que se lee, para el log.
const wchar_t* file() noexcept;

} // namespace first_person
