cmake_minimum_required(VERSION 3.22)
project(RingModAU VERSION 0.1.16 LANGUAGES C CXX OBJCXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(JUCE_DIR "${CMAKE_CURRENT_BINARY_DIR}/vendor/JUCE" CACHE PATH "JUCE source")
add_subdirectory("${JUCE_DIR}" juce EXCLUDE_FROM_ALL)
# JUCE 8.0.6 returns an owned CFString from toCFString(). Avoid retaining it
# twice when the AU builds the list of discrete parameter names. Apply the
# change only to a generated copy, leaving the shared JUCE checkout intact.
get_target_property(au_sources juce_audio_plugin_client_AU INTERFACE_SOURCES)
set(client "${JUCE_DIR}/modules/juce_audio_plugin_client")
set(wrapper "juce_audio_plugin_client_AU_1.mm")
file(READ "${client}/${wrapper}" wrapper_src)
string(REPLACE "CFStringCreateCopy (nullptr, (getTextValue (value).toCFString()))"
               "getTextValue (value).toCFString()" wrapper_fixed "${wrapper_src}")
# The AU property switch resets the processor on entry to bypass in JUCE
# 8.0.6. Our parameter already performs a ramp. Keep its signal history and
# leave explicit AudioUnitReset, prepare and cleanup entirely intact.
set(reset_condition "if (! currentlyBypassed && IsInitialized())")
string(FIND "${wrapper_fixed}" "${reset_condition}" reset_location)
if(reset_location EQUAL -1)
    message(FATAL_ERROR "Review host bypass handling for this JUCE version before building Ring Mod")
endif()
string(REPLACE "${reset_condition}"
    "if (bypassParam == nullptr && ! currentlyBypassed && IsInitialized())"
    wrapper_fixed "${wrapper_fixed}")
if(NOT wrapper_fixed STREQUAL wrapper_src)
    set(patched "${CMAKE_CURRENT_BINARY_DIR}/au_wrapper.mm")
    file(CONFIGURE OUTPUT "${patched}" CONTENT "@wrapper_fixed@" @ONLY)
    list(FILTER au_sources EXCLUDE REGEX "juce_audio_plugin_client_AU_1[.]mm$")
    list(APPEND au_sources "${patched}")
    set_property(TARGET juce_audio_plugin_client_AU PROPERTY INTERFACE_SOURCES "${au_sources}")
    target_include_directories(juce_audio_plugin_client_AU INTERFACE "${client}")
endif()
juce_add_plugin(RingMod
    COMPANY_NAME "Chicken Chukka" PRODUCT_NAME "Ring Mod"
    BUNDLE_ID "audio.chickenchukka.ringmod.au" PLUGIN_MANUFACTURER_CODE ChCk PLUGIN_CODE RmG1
    FORMATS AU IS_SYNTH FALSE NEEDS_MIDI_INPUT TRUE NEEDS_MIDI_OUTPUT FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE AU_MAIN_TYPE kAudioUnitType_MusicEffect)
target_sources(RingMod PRIVATE Processor.cpp Editor.cpp Bank.cpp)
target_include_directories(RingMod PUBLIC . ../src)
target_compile_definitions(RingMod PUBLIC JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0)
target_link_libraries(RingMod PRIVATE juce::juce_audio_processors juce::juce_gui_basics)
file(GLOB patches "../Examples/*.rmpreset")
set_source_files_properties(${patches} PROPERTIES MACOSX_PACKAGE_LOCATION "Resources/Examples")
set_source_files_properties(../panel-v3.png "${JUCE_DIR}/LICENSE.md" PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
target_sources(RingMod_AU PRIVATE ${patches} ../panel-v3.png "${JUCE_DIR}/LICENSE.md")
add_custom_command(TARGET RingMod_AU POST_BUILD
    COMMAND /usr/bin/codesign --force --sign - --timestamp=none "$<TARGET_BUNDLE_DIR:RingMod_AU>" VERBATIM)

add_executable(RingModChecks EXCLUDE_FROM_ALL tests/Panel.cpp)
target_include_directories(RingModChecks PRIVATE "${JUCE_DIR}/modules")
target_compile_definitions(RingModChecks PRIVATE JUCE_GLOBAL_MODULE_SETTINGS_INCLUDED=1)
target_link_libraries(RingModChecks PRIVATE RingMod)
