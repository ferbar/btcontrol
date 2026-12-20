#include <stdio.h>
#include <assert.h>
#include <iostream>
#include <memory>
#include <stdarg.h>
#include <cctype>
#include <algorithm>
#include <string.h>
#include <unistd.h>

#include "utils.h"

#ifdef HAVE_BACKTRACE
	#include <backtrace.h>
	#include <cxxabi.h>
	#include <dlfcn.h>
#elif defined HAVE_EXECINFO
	// fürs backtrace:
	#include <execinfo.h>
	// fürs demangle:
	#include <cxxabi.h>
	#include <dlfcn.h>
#endif

// fürs catch all
#include <exception>
#include <typeinfo>

#define TAG "backtrace"


#ifdef HAVE_BACKTRACE

// backtrace init
// Geht problemlos, solange keine globalen Konstruktoren vor main() werfen:
namespace utils {
	static struct backtrace_state* btstate = backtrace_create_state(NULL, 1, NULL, NULL);
}

// Callback für jeden einzelnen Stack-Frame
static int bt_callback(void* /*data*/, uintptr_t pc, const char* filename, int lineno, const char* function) {
	// Interne Throw-Funktionen von libstdc++ überspringen, damit der Trace direkt bei deinem Code startet
	if (function && (
				std::string(function).find("__cxa_throw") != std::string::npos ||
				std::string(function).find("__throw_") != std::string::npos)) {
		return 0;
	}

	const char* func_name = "??";
	char* demangled = NULL;

	if (function) {
		int status = 0;
		demangled = abi::__cxa_demangle(function, NULL, NULL, &status);
		func_name = (status == 0 && demangled) ? demangled : function;
	}

	if (filename) {
		std::fprintf(stderr, "  at %s (%s:%d)\n", func_name, filename, lineno);
	} else {
		std::fprintf(stderr, "  at %s [0x%lx]\n", func_name, (unsigned long)pc);
	}

	std::free(demangled);
	return 0; // 0 = weiter den Stack hochlaufen
}

void utils::dumpBacktrace()
{
	std::fprintf(stderr, "\n=== BACKTRACE ==============\n");
    
    if (utils::btstate) {
        // '2' überspringt __cxa_throw und backtrace_full selbst
        backtrace_full(utils::btstate, 2, bt_callback, NULL, NULL);
    }
    std::fprintf(stderr, "==============================\n\n");
}

#elif defined HAVE_EXECINFO
void utils::dumpBacktrace()
{
	void *array[10];
	size_t size;

	// get void*'s for all entries on the stack
	size = backtrace(array, 10);

	// print out all the frames to stderr das kamma mit addr2line noch anschaun dann:
	//fprintf(stderr, "Error: %s size=%zd\n", what.c_str(), size);
	backtrace_symbols_fd(array, size, STDERR_FILENO);
	/*
	messages = backtrace_symbols(array, size);

	// skip first stack frame (points here)
	for (i = 1; i < size && messages != NULL; ++i) {
		fprintf(stderr, "[bt]: (%d) %s\n", i, messages[i]);
	}
	free(messages);

	*/

	// http://stackoverflow.com/questions/77005/how-to-generate-a-stacktrace-when-my-gcc-c-app-crashes

	char ** messages = backtrace_symbols(array, size);    

	// skip first stack frame (points here)
	for (size_t i = 1; i < size && messages != NULL; ++i) {
		char *mangled_name = 0, *offset_begin = 0, *offset_end = 0;

		// find parantheses and +address offset surrounding mangled name
		for (char *p = messages[i]; *p; ++p) {
			if (*p == '(') {
				mangled_name = p; 
			} else if (*p == '+') {
				offset_begin = p;
			} else if (*p == ')') {
				offset_end = p;
				break;
			}
		}

		// if the line could be processed, attempt to demangle the symbol
		if (mangled_name && offset_begin && offset_end && mangled_name < offset_begin) {
			*mangled_name++ = '\0';
			*offset_begin++ = '\0';
			*offset_end++ = '\0';

			int status;
			char * real_name = abi::__cxa_demangle(mangled_name, 0, 0, &status);

			// if demangling is successful, output the demangled function name
			if (status == 0) {    
				std::cerr << "[bt]: (" << i << ") " << messages[i] << " : " 
					<< real_name << "+" << offset_begin << offset_end 
					<< std::endl;

			}
			// otherwise, output the mangled function name
			else {
				std::cerr << "[bt]: (" << i << ") " << messages[i] << " : " 
					<< mangled_name << "+" << offset_begin << offset_end 
					<< std::endl;
			}
			free(real_name);
		}
		// otherwise, print the whole line
		else {
			std::cerr << "[bt]: (" << i << ") " << messages[i] << std::endl;
		}
	}
	std::cerr << std::endl;

	free(messages);
}
#endif


// Hook für ALLE C++ Exceptions
typedef void (*cxa_throw_type)(void*, void*, void (*)(void*));

extern "C" void __cxa_throw(void* thrown_exception, void* tinfo_raw, void (*dest)(void*))
{
    std::fprintf(stderr, "\n=== C++ EXCEPTION ===\n");

    auto* tinfo = static_cast<const std::type_info*>(tinfo_raw);
    if (tinfo && thrown_exception) {
        int st = 0;
        char* dem = abi::__cxa_demangle(tinfo->name(), nullptr, nullptr, &st);
        std::fprintf(stderr, "type: %s\n", st == 0 ? dem : tinfo->name());
        std::free(dem);

        void* adjusted = thrown_exception;
        if (typeid(std::exception).__do_catch(tinfo, &adjusted, 0)) {
            const auto* e = static_cast<const std::exception*>(adjusted);
            std::fprintf(stderr, "what(): %s\n", e->what());
        } else {
            std::fprintf(stderr, "no std::exception\n");
        }
    } else {
        std::fprintf(stderr, "no typeinfo\n");
    }

    utils::dumpBacktrace();

    static cxa_throw_type orig = (cxa_throw_type)dlsym(RTLD_NEXT, "__cxa_throw");
    orig(thrown_exception, tinfo_raw, dest);
    __builtin_unreachable();
}
