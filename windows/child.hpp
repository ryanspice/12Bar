#pragma once
#include "host.hpp"

// A full path from the PATH, or nothing. The current folder comes last.
inline wstring onPath(const wchar_t* name) {
    SetSearchPathMode(BASE_SEARCH_PATH_ENABLE_SAFE_SEARCHMODE);
    wchar_t path[2048]{};
    const DWORD n=SearchPathW(nullptr,name,nullptr,2048,path,nullptr);
    return n && n<2048?path:L"";
}

// A console program on private pipes. It and everything it started end with us.
class Child {
    HANDLE process{},job{},in{},out{};
    std::string buffer;
public:
    Child()=default;
    Child(const Child&)=delete;
    Child& operator=(const Child&)=delete;
    ~Child() { close(); }
    void close() {
        endInput();
        if (process && WaitForSingleObject(process,300)==WAIT_TIMEOUT && job) TerminateJobObject(job,1);
        for (auto* h:{&out,&process,&job}) { if (*h) CloseHandle(*h); *h=nullptr; }
        buffer.clear();
    }
    void endInput() { if (in) CloseHandle(in); in=nullptr; }
    // With errors, what the program reports on stderr joins its output.
    bool start(wstring command,const fs::path& folder,bool errors=false) {
        close();
        SECURITY_ATTRIBUTES pass{sizeof(pass),nullptr,TRUE};
        HANDLE childIn=nullptr, childOut=nullptr, quiet=INVALID_HANDLE_VALUE;
        if (!CreatePipe(&childIn,&in,&pass,1<<16) || !CreatePipe(&out,&childOut,&pass,1<<18)) { if (childIn) CloseHandle(childIn); close(); return false; }
        SetHandleInformation(in,HANDLE_FLAG_INHERIT,0);
        SetHandleInformation(out,HANDLE_FLAG_INHERIT,0);
        quiet=CreateFileW(L"NUL",GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,&pass,OPEN_EXISTING,0,nullptr);
        // Name what the child inherits, so it holds none of the bar's other handles.
        HANDLE given[]={childIn,childOut,quiet};
        SIZE_T size=0;
        InitializeProcThreadAttributeList(nullptr,1,0,&size);
        vector<BYTE> block(size);
        STARTUPINFOEXW info{};
        info.StartupInfo.cb=sizeof(info);
        info.StartupInfo.dwFlags=STARTF_USESTDHANDLES;
        info.StartupInfo.hStdInput=childIn; info.StartupInfo.hStdOutput=childOut; info.StartupInfo.hStdError=errors?childOut:quiet;
        info.lpAttributeList=reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(block.data());
        PROCESS_INFORMATION made{};
        bool ok=InitializeProcThreadAttributeList(info.lpAttributeList,1,0,&size)!=FALSE;
        if (ok) {
            ok=UpdateProcThreadAttribute(info.lpAttributeList,0,PROC_THREAD_ATTRIBUTE_HANDLE_LIST,given,sizeof(given),nullptr,nullptr) &&
                CreateProcessW(nullptr,command.data(),nullptr,nullptr,TRUE,CREATE_NO_WINDOW|CREATE_SUSPENDED|EXTENDED_STARTUPINFO_PRESENT|BELOW_NORMAL_PRIORITY_CLASS,
                    nullptr,folder.c_str(),&info.StartupInfo,&made);
            DeleteProcThreadAttributeList(info.lpAttributeList);
        }
        CloseHandle(childIn); CloseHandle(childOut);
        if (quiet!=INVALID_HANDLE_VALUE) CloseHandle(quiet);
        if (!ok) { close(); return false; }
        process=made.hProcess;
        job=CreateJobObjectW(nullptr,nullptr);
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limit{};
        limit.BasicLimitInformation.LimitFlags=JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        if (job) { SetInformationJobObject(job,JobObjectExtendedLimitInformation,&limit,sizeof(limit)); AssignProcessToJobObject(job,process); }
        ResumeThread(made.hThread);
        CloseHandle(made.hThread);
        return true;
    }
    bool open() const { return process!=nullptr; }
    bool write(const std::string& text) {
        for (size_t at=0;at<text.size();) {
            DWORD wrote=0;
            if (!in || !WriteFile(in,text.data()+at,static_cast<DWORD>(text.size()-at),&wrote,nullptr) || !wrote) return false;
            at+=wrote;
        }
        return true;
    }
    // 1 with a line, 0 when nothing is waiting, -1 once the program has gone.
    int line(std::string& result) {
        for (;;) {
            if (const auto end=buffer.find('\n');end!=std::string::npos) {
                result=buffer.substr(0,end);
                buffer.erase(0,end+1);
                return 1;
            }
            DWORD waiting=0;
            if (!out || !PeekNamedPipe(out,nullptr,0,nullptr,&waiting,nullptr) || buffer.size()>(8u<<20)) return -1;
            if (!waiting) return 0;
            char bytes[8192];
            DWORD got=0;
            if (!ReadFile(out,bytes,std::min<DWORD>(waiting,sizeof(bytes)),&got,nullptr) || !got) return -1;
            buffer.append(bytes,got);
        }
    }
    std::string rest() { return std::exchange(buffer,{}); }
    int exitCode(DWORD waitMs) {
        DWORD code=1;
        if (!process || WaitForSingleObject(process,waitMs)!=WAIT_OBJECT_0 || !GetExitCodeProcess(process,&code)) return -1;
        return static_cast<int>(code);
    }
};
