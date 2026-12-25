using System;
using System.ComponentModel;
using System.Runtime.InteropServices;

// Developer diagnostic only. No process priority, affinity or system policy.
public sealed class CloudbreakArenaThreadQos : IDisposable
{
    [StructLayout(LayoutKind.Sequential)]
    public struct State { public uint Version, ControlMask, StateMask; }

    private const uint ExecutionSpeed = 1;
    private const int ThreadPowerThrottling = 3;
    private const uint Access = 0x0020 | 0x0040 | 0x0800;
    private static readonly uint StateSize = (uint)Marshal.SizeOf(typeof(State));
    private IntPtr handle;
    private bool changed;
    public uint ThreadId { get; private set; }
    public State Before { get; private set; }
    public State After { get; private set; }

    [DllImport("kernel32.dll", SetLastError=true)] private static extern IntPtr OpenThread(uint access, bool inherit, uint thread);
    [DllImport("kernel32.dll", SetLastError=true)] private static extern uint GetProcessIdOfThread(IntPtr thread);
    [DllImport("kernel32.dll", SetLastError=true)] private static extern bool GetThreadInformation(IntPtr thread, int kind, ref State state, uint size);
    [DllImport("kernel32.dll", SetLastError=true)] private static extern bool SetThreadInformation(IntPtr thread, int kind, ref State state, uint size);
    [DllImport("kernel32.dll", SetLastError=true)] private static extern bool GetExitCodeThread(IntPtr thread, out uint exitCode);
    [DllImport("kernel32.dll")] private static extern bool CloseHandle(IntPtr handle);

    private State Read()
    {
        var value = new State { Version=1 };
        if (!GetThreadInformation(handle, ThreadPowerThrottling, ref value, StateSize))
            throw new Win32Exception(Marshal.GetLastWin32Error(), "Cannot read the owned thread's QoS");
        return value;
    }

    public static CloudbreakArenaThreadQos Begin(uint pid, uint thread)
    {
        var lease = new CloudbreakArenaThreadQos { ThreadId=thread, handle=OpenThread(Access, false, thread) };
        if (lease.handle==IntPtr.Zero) throw new Win32Exception(Marshal.GetLastWin32Error());
        try
        {
            if (GetProcessIdOfThread(lease.handle)!=pid) throw new InvalidOperationException("QoS target is not the owned game client");
            lease.Before = lease.Read();
            var state = lease.Before;
            state.ControlMask |= ExecutionSpeed;
            state.StateMask &= ~ExecutionSpeed;
            if (!SetThreadInformation(lease.handle, ThreadPowerThrottling, ref state, StateSize))
                throw new Win32Exception(Marshal.GetLastWin32Error(), "Cannot request HighQoS for the owned thread");
            lease.changed=true;
            lease.After=lease.Read();
            if ((lease.After.ControlMask&ExecutionSpeed)==0 || (lease.After.StateMask&ExecutionSpeed)!=0)
                throw new InvalidOperationException("Requested thread QoS was not reported by Windows");
            return lease;
        }
        catch { lease.Dispose(); throw; }
    }

    public string Restore()
    {
        if (handle==IntPtr.Zero) return "already_closed";
        try
        {
            if (!changed) return "unchanged";
            uint code;
            if (GetExitCodeThread(handle, out code) && code!=259) return "thread_exited";
            var state = Before;
            if (!SetThreadInformation(handle, ThreadPowerThrottling, ref state, StateSize))
                return "restore_failed_"+Marshal.GetLastWin32Error();
            var restored=Read();
            return restored.ControlMask==Before.ControlMask && restored.StateMask==Before.StateMask
                ? "restored" : "restore_readback_mismatch";
        }
        finally { CloseHandle(handle);handle=IntPtr.Zero; }
    }

    public void Dispose() { Restore(); }
}
