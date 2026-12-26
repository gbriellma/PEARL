# Testes no PC do codigo portavel (src/core) + FatFs.
#   mkdir -p saida && cmake -S test/host -B build_host && cmake --build build_host && build_host/host_test saida/
#   'saida/' precisa existir: o host_test grava arquivos extraidos e nao cria o diretorio.
cmake_minimum_required(VERSION 3.13)
project(pearl_host_test C CXX)
set(CMAKE_CXX_STANDARD 17)
set(ROOT ${CMAKE_CURRENT_LIST_DIR}/../..)
file(GLOB CORE ${ROOT}/src/core/*.cpp)
add_executable(host_test host_test.cpp ${CORE} ${ROOT}/lib/fatfs/src/ff.c ${ROOT}/lib/fatfs/src/ffunicode.c)
target_include_directories(host_test PRIVATE ${ROOT}/include ${ROOT}/src/core ${ROOT}/lib/fatfs/src)
target_compile_definitions(host_test PRIVATE PEARL_HOST=1)
set_source_files_properties(${ROOT}/lib/fatfs/src/ff.c ${ROOT}/lib/fatfs/src/ffunicode.c PROPERTIES COMPILE_OPTIONS "-w")
target_compile_options(host_test PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-Wall -Wextra -Wno-missing-field-initializers -fsanitize=address,undefined>)
target_link_options(host_test PRIVATE -fsanitize=address,undefined)
target_link_libraries(host_test m)
