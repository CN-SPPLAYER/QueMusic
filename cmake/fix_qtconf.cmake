# 修复 windeployqt 生成的 qt.conf：
# windeployqt 把 --qmldir 的构建机绝对路径写进 QmlImports，部署到其他电脑后该路径
# 不存在，QML 模块（QtQuick.Controls 等）加载失败导致窗口打不开。改成相对 exe 的 qml。
#   cmake -DQM_DEPLOY_DIR=<bin> -P cmake/fix_qtconf.cmake
if(NOT DEFINED QM_DEPLOY_DIR)
    message(FATAL_ERROR "fix_qtconf.cmake: 需要 -DQM_DEPLOY_DIR=<部署目录>")
endif()

set(_conf "${QM_DEPLOY_DIR}/qt.conf")
if(NOT EXISTS "${_conf}")
    file(WRITE "${_conf}" "[Paths]\nQmlImports = qml\n")
    message(STATUS "[fix_qtconf] 新建 ${_conf} -> QmlImports = qml")
    return()
endif()

file(STRINGS "${_conf}" _lines)
set(_out "")
set(_found FALSE)
foreach(_line IN LISTS _lines)
    if(_line MATCHES "^QmlImports")
        set(_line "QmlImports = qml")
        set(_found TRUE)
    endif()
    string(APPEND _out "${_line}\n")
endforeach()
if(NOT _found)
    string(APPEND _out "QmlImports = qml\n")
endif()
file(WRITE "${_conf}" "${_out}")
message(STATUS "[fix_qtconf] ${_conf} -> QmlImports = qml")
