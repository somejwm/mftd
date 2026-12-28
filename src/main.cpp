#include "runtime.hpp"

#include <iostream>
#include <mutex>
#include <string_view>

namespace mftd {
namespace {
wchar_t name[] = L"mftd";
HANDLE stopEvent{};
fs::path ini;
SERVICE_STATUS_HANDLE reporter{};
std::mutex statusLock;

fs::path executable() {
    std::wstring path(32768, L'\0');
    auto n = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
    if (!n || n == path.size()) fail("Locate executable", GetLastError());
    path.resize(n);
    return path;
}

struct Winsock {
    Winsock() {
        WSADATA data{};
        if (auto result = WSAStartup(MAKEWORD(2, 2), &data)) fail("WSAStartup", result);
    }
    ~Winsock() { WSACleanup(); }
};

struct Service {
    SC_HANDLE value;
    explicit Service(SC_HANDLE handle) : value(handle) {
        if (!handle) fail("Open service manager or service (run as administrator)", GetLastError());
    }
    ~Service() { CloseServiceHandle(value); }
    Service(const Service&) = delete;
};

void install() {
    Service manager(OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CREATE_SERVICE));
    const auto command = L"\"" + executable().wstring() + L"\" --service --config \"" + ini.wstring() + L"\"";
    Service service(CreateServiceW(manager.value, name, L"MFTD network service", SERVICE_QUERY_STATUS,
        SERVICE_WIN32_OWN_PROCESS, SERVICE_DEMAND_START, SERVICE_ERROR_NORMAL, command.c_str(),
        nullptr, nullptr, nullptr, L"NT AUTHORITY\\LocalService", nullptr));
    std::cout << "Registered mftd for manual start. Use Start-Service mftd.\n";
}

void uninstall() {
    Service manager(OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT));
    Service service(OpenServiceW(manager.value, name, SERVICE_STOP | SERVICE_QUERY_STATUS | DELETE));
    SERVICE_STATUS status{};
    bool requested = false;
    for (int tries = 0; ; ++tries) {
        if (!QueryServiceStatus(service.value, &status)) fail("Query service", GetLastError());
        if (status.dwCurrentState == SERVICE_STOPPED) break;
        if (tries == 100) throw std::runtime_error("Timed out stopping mftd");
        if (status.dwCurrentState == SERVICE_RUNNING && !requested) {
            if (!ControlService(service.value, SERVICE_CONTROL_STOP, &status)) fail("Stop service", GetLastError());
            requested = true;
        }
        Sleep(200);
    }
    if (!DeleteService(service.value)) fail("Unregister service", GetLastError());
    std::cout << "Removed the mftd registration. Files were retained.\n";
}

void report(DWORD next, DWORD code = ERROR_SUCCESS) {
    std::lock_guard guard(statusLock);
    SERVICE_STATUS status{};
    status.dwServiceType = SERVICE_WIN32_OWN_PROCESS;
    status.dwCurrentState = next;
    status.dwWin32ExitCode = code;
    if (next == SERVICE_RUNNING) status.dwControlsAccepted = SERVICE_ACCEPT_STOP | SERVICE_ACCEPT_SHUTDOWN;
    if (next == SERVICE_START_PENDING || next == SERVICE_STOP_PENDING) {
        status.dwCheckPoint = 1;
        status.dwWaitHint = 20000;
    }
    SetServiceStatus(reporter, &status);
}

void WINAPI control(DWORD action) {
    if (action == SERVICE_CONTROL_STOP || action == SERVICE_CONTROL_SHUTDOWN) {
        report(SERVICE_STOP_PENDING);
        SetEvent(stopEvent);
    }
}

void WINAPI serviceMain(DWORD, LPWSTR*) {
    reporter = RegisterServiceCtrlHandlerW(name, control);
    if (!reporter) return;
    report(SERVICE_START_PENDING);
    DWORD code = ERROR_SUCCESS;
    try {
        run(loadConfig(ini), stopEvent, [] { report(SERVICE_RUNNING); }, 0);
    } catch (const std::exception& e) {
        code = ERROR_EXCEPTION_IN_SERVICE;
        if (auto source = RegisterEventSourceW(nullptr, name)) {
            const char* text = e.what();
            ReportEventA(source, EVENTLOG_ERROR_TYPE, 0, 1, nullptr, 1, 0, &text, nullptr);
            DeregisterEventSource(source);
        }
    }
    report(SERVICE_STOPPED, code);
}

BOOL WINAPI consoleHandler(DWORD action) {
    if (action != CTRL_C_EVENT && action != CTRL_BREAK_EVENT) return FALSE;
    SetEvent(stopEvent);
    return TRUE;
}

void help() {
    std::cout << "MFTD " MFTD_VERSION " for Windows 11 x64\n"
                 "  mftd -v [--config PATH] [--run-for SECONDS]   Run in the console (Ctrl+C stops)\n"
                 "  mftd --check [--config PATH]                   Validate without starting services\n"
                 "  mftd -i [--config PATH]                        Register service as administrator\n"
                 "  mftd -u                                        Stop and unregister service\n"
                 "  mftd --version                                 Print version\n";
}

int execute(int argc, wchar_t** argv) {
    if (argc == 1) { help(); return 0; }
    const std::wstring_view mode = argv[1];
    if (argc == 2) {
        if (mode == L"--help" || mode == L"-h" || mode == L"/?") { help(); return 0; }
        if (mode == L"--version") { std::cout << MFTD_VERSION "\n"; return 0; }
        if (mode == L"-u" || mode == L"--uninstall") { uninstall(); return 0; }
    }
    const bool console = mode == L"-v" || mode == L"--console";
    const bool registration = mode == L"-i" || mode == L"--install";
    if (!console && !registration && mode != L"--check" && mode != L"--service")
        throw std::runtime_error("Unknown command. Use --help");
    unsigned seconds = 0;
    for (int i = 2; i < argc; i += 2) {
        std::wstring_view flag = argv[i];
        if (i + 1 >= argc || !*argv[i + 1]) throw std::runtime_error("Expected option value");
        if (flag == L"--config" && ini.empty()) ini = fs::absolute(argv[i + 1]).lexically_normal();
        else if (console && flag == L"--run-for" && !seconds) {
            wchar_t* end{};
            auto n = std::wcstoul(argv[i + 1], &end, 10);
            if (*end || !n || n > 86400) throw std::runtime_error("Expected 1 to 86400 seconds");
            seconds = n;
        } else throw std::runtime_error("Unknown or repeated option. Use --help");
    }
    if (ini.empty()) {
        auto bin = executable().parent_path();
        ini = bin / L"mftd.ini";
        if (!fs::exists(ini)) ini = bin.parent_path() / L"etc" / L"mftd.ini";
    }
    Winsock winsock;
    Config config;
    if (mode != L"--service") {
        config = loadConfig(ini);
        if (mode == L"--check") {
            std::cout << "Configuration OK. No listeners started.\n";
            return 0;
        }
        if (registration) { install(); return 0; }
    }
    stopEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!stopEvent) fail("Create stop event", GetLastError());
    if (console) {
        if (!SetConsoleCtrlHandler(consoleHandler, TRUE)) fail("Set console handler", GetLastError());
        run(config, stopEvent, [] {}, seconds);
        SetConsoleCtrlHandler(consoleHandler, FALSE);
    } else {
        SERVICE_TABLE_ENTRYW table[] = {{name, serviceMain}, {nullptr, nullptr}};
        if (!StartServiceCtrlDispatcherW(table)) fail("Service dispatcher (use -v in a console)", GetLastError());
    }
    CloseHandle(stopEvent);
    return 0;
}
} // namespace
} // namespace mftd

int wmain(int argc, wchar_t** argv) {
    try { return mftd::execute(argc, argv); }
    catch (const std::exception& e) {
        std::cerr << "mftd: " << e.what() << '\n';
        return 1;
    }
}
