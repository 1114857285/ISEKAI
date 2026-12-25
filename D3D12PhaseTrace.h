#pragma once
// Borrowed by a pass on the active DIRECT recording. Only the caller
// opens/closes the timing graph. No second list, fences or CPU waits.
struct D3D12PhaseTrace {
    virtual void Pass(const char* name)=0;
protected:
    ~D3D12PhaseTrace()=default;
};
