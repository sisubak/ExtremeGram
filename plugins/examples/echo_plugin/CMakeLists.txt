cmake_minimum_required(VERSION 3.20)
project(extremegram_echo_plugin C)

add_library(extremegram_echo_plugin SHARED echo_plugin.c)

target_include_directories(
	extremegram_echo_plugin
	PRIVATE
	"${CMAKE_CURRENT_SOURCE_DIR}/../../../Telegram/SourceFiles/plugins")

set_target_properties(
	extremegram_echo_plugin
	PROPERTIES
	PREFIX ""
	OUTPUT_NAME "echo_plugin")

if(MSVC)
	target_compile_options(extremegram_echo_plugin PRIVATE /W4)
else()
	target_compile_options(
		extremegram_echo_plugin
		PRIVATE
		-Wall
		-Wextra
		-fvisibility=hidden)
endif()
