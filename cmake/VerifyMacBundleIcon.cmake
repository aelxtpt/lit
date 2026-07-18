if(NOT DEFINED OIT_APP_BUNDLE)
  message(FATAL_ERROR "OIT_APP_BUNDLE was not provided")
endif()

set(OIT_INFO_PLIST "${OIT_APP_BUNDLE}/Contents/Info.plist")
set(OIT_BUNDLE_ICON "${OIT_APP_BUNDLE}/Contents/Resources/OIT.icns")
set(OIT_RUNTIME_ICON
    "${OIT_APP_BUNDLE}/Contents/Resources/icons/io.github.aelxtpt.oit.png")

foreach(OIT_RESOURCE IN ITEMS
    "${OIT_INFO_PLIST}"
    "${OIT_BUNDLE_ICON}"
    "${OIT_RUNTIME_ICON}")
  if(NOT EXISTS "${OIT_RESOURCE}")
    message(FATAL_ERROR "Missing macOS icon resource: ${OIT_RESOURCE}")
  endif()
endforeach()

file(READ "${OIT_INFO_PLIST}" OIT_INFO_CONTENT)
if(NOT OIT_INFO_CONTENT MATCHES
    "<key>CFBundleIconFile</key>[ \t\r\n]*<string>OIT.icns</string>")
  message(FATAL_ERROR "CFBundleIconFile does not reference OIT.icns")
endif()
