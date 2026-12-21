# Read by VPX's build to add this plugin where VPX cannot load plugins when it runs (iOS, Android):
#   cmake -DVPX_EXTRA_STATIC_PLUGIN_DIRS=<this folder> ...
# The plugin and Godot are one library, which VPX's library links and its application packages.

if(PLATFORM STREQUAL "android")
   set(GMC_PLUGIN_LIBRARY "${CMAKE_CURRENT_LIST_DIR}/libGMCPlugin.so")
   list(APPEND VPX_EXTRA_STATIC_PLUGIN_LIBS "${GMC_PLUGIN_LIBRARY}")
elseif(PLATFORM STREQUAL "ios")
   set(GMC_PLUGIN_LIBRARY "${CMAKE_CURRENT_LIST_DIR}/GMCPlugin.framework")
   list(APPEND VPX_EXTRA_STATIC_PLUGIN_LIBS "${GMC_PLUGIN_LIBRARY}/GMCPlugin")
else()
   message(FATAL_ERROR "The GMC plugin is not available for ${PLATFORM} this way")
endif()
if(NOT EXISTS "${GMC_PLUGIN_LIBRARY}")
   message(FATAL_ERROR "${CMAKE_CURRENT_LIST_DIR} holds no GMC plugin built for ${PLATFORM}")
endif()

list(APPEND VPX_EXTRA_STATIC_PLUGINS GMC)
list(APPEND VPX_EXTRA_STATIC_PLUGIN_RUNTIME_FILES "${GMC_PLUGIN_LIBRARY}")
list(APPEND VPX_EXTRA_STATIC_PLUGIN_ASSETS "gmc=${CMAKE_CURRENT_LIST_DIR}/assets")
