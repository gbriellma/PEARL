# PlatformIO pre-script: compila todo C++ como C++17.
# O builder picosdk do maxgerhardt nao passa -std; o GCC 9.3 usaria gnu++14.
# Vai em CXXFLAGS (nao em build_flags) para nao gerar aviso nos fontes C do SDK.
Import("env")  # noqa: F821

env.Append(CXXFLAGS=["-std=gnu++17"])  # noqa: F821
# O linker da newlib-nano so inclui os formatadores decimais quando solicitados.
env.Append(LINKFLAGS=["-Wl,-u,_printf_float"])  # noqa: F821
