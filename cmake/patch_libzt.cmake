set(controls "${SOURCE_DIR}/src/Controls.cpp")
file(READ "${controls}" content)
string(REGEX REPLACE "\n[ \t]*pthread_exit\\(0\\);" "" patched "${content}")
if(NOT patched STREQUAL content)
  file(WRITE "${controls}" "${patched}")
endif()

set(cmake_file "${SOURCE_DIR}/CMakeLists.txt")
file(READ "${cmake_file}" cmake_content)
set(cmake_original "${cmake_content}")
string(REPLACE "set(ZT_FLAGS \"\${ZT_FLAGS} -D_USING_LWIP_DEFINITIONS_=0\")"
  "set(ZT_FLAGS \"\${ZT_FLAGS} -D_USING_LWIP_DEFINITIONS_=0 -DOMIT_JSON_SUPPORT=1\")" cmake_content "${cmake_content}")
string(REPLACE "set(ws2_32_LIBRARY_PATH \"\${WINLIBDIR}/WS2_32.Lib\")"
  "set(ws2_32_LIBRARY_PATH ws2_32)" cmake_content "${cmake_content}")
string(REPLACE "set(shlwapi_LIBRARY_PATH \"\${WINLIBDIR}/ShLwApi.Lib\")"
  "set(shlwapi_LIBRARY_PATH shlwapi)" cmake_content "${cmake_content}")
string(REPLACE "set(iphlpapi_LIBRARY_PATH \"\${WINLIBDIR}/iphlpapi.Lib\")"
  "set(iphlpapi_LIBRARY_PATH iphlpapi)" cmake_content "${cmake_content}")
string(REPLACE "target_compile_definitions(\n    miniupnpc_pic\n    PRIVATE MACOSX"
  "target_compile_definitions(\n    miniupnpc_pic\n    PRIVATE" cmake_content "${cmake_content}")
string(FIND "${cmake_content}" "target_compile_definitions(miniupnpc_pic PRIVATE MACOSX)" has_darwin_guard)
if(has_darwin_guard EQUAL -1)
  string(REPLACE "set_target_properties(miniupnpc_pic PROPERTIES POSITION_INDEPENDENT_CODE ON)"
    "if(BUILD_DARWIN AND NOT BUILD_IOS_FRAMEWORK)\n    target_compile_definitions(miniupnpc_pic PRIVATE MACOSX)\nendif()\nset_target_properties(miniupnpc_pic PROPERTIES POSITION_INDEPENDENT_CODE ON)"
    cmake_content "${cmake_content}")
endif()
string(REPLACE "$<TARGET_OBJECTS:lwip_pic> \${libztSrcGlob})"
  "$<TARGET_OBJECTS:lwip_pic>)" cmake_content "${cmake_content}")
if(NOT cmake_content STREQUAL cmake_original)
  file(WRITE "${cmake_file}" "${cmake_content}")
endif()

set(phy_hpp "${SOURCE_DIR}/ext/ZeroTierOne/osdep/Phy.hpp")
file(READ "${phy_hpp}" phy_content)
string(FIND "${phy_content}" "#include <windows.h>\n#include \"../node/Metrics.hpp\"" phy_has_metrics)
if(phy_has_metrics EQUAL -1)
  string(REPLACE "#include <windows.h>\n"
    "#include <windows.h>\n#include \"../node/Metrics.hpp\"\n" phy_patched "${phy_content}")
  if(NOT phy_patched STREQUAL phy_content)
    file(WRITE "${phy_hpp}" "${phy_patched}")
  endif()
endif()

if(NOT COMPILER_ID MATCHES "Clang" OR COMPILER_VERSION VERSION_LESS 18)
  return()
endif()
set(target "${SOURCE_DIR}/ext/ZeroTierOne/node/AES_aesni.cpp")
file(READ "${target}" content)
set(original "${content}")
string(FIND "${content}" "avx512bw,evex512" found)
if(found EQUAL -1)
  string(REPLACE "avx512f,avx512bw\"" "avx512f,avx512bw,evex512\"" content "${content}")
endif()
if(NOT content STREQUAL original)
  file(WRITE "${target}" "${content}")
endif()
