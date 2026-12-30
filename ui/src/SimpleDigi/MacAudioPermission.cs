using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;

namespace SimpleDigi;

public enum MacMicStatus
{
    NotDetermined = 0,
    Restricted = 1,
    Denied = 2,
    Authorized = 3,
}

/// <summary>
/// Checks and requests macOS microphone (TCC) access for audio input via
/// AVCaptureDevice. CoreAudio gates every audio input device — including a
/// radio's USB Audio CODEC — behind kTCCServiceMicrophone and silently feeds
/// zeros until the bundle holds permission.
/// </summary>
internal static unsafe class MacAudioPermission
{
    private const string LibObjC = "/usr/lib/libobjc.A.dylib";
    private const string LibSystem = "/usr/lib/libSystem.B.dylib";
    private const string FoundationFramework = "/System/Library/Frameworks/Foundation.framework/Foundation";
    private const string AvFoundationFramework = "/System/Library/Frameworks/AVFoundation.framework/AVFoundation";
    private const int BlockIsGlobal = 1 << 28;

    private static readonly object Gate = new();
    private static bool _initialized;
    private static bool _available;
    private static nint _avCaptureDeviceClass;
    private static nint _selAuthStatus;
    private static nint _selRequestAccess;
    private static nint _avMediaTypeAudio;
    private static BlockLiteral* _completionBlock;
    private static TaskCompletionSource<bool>? _pending;

    [StructLayout(LayoutKind.Sequential)]
    private struct BlockDescriptor
    {
        public nuint Reserved;
        public nuint Size;
    }

    [StructLayout(LayoutKind.Sequential)]
    private struct BlockLiteral
    {
        public nint Isa;
        public int Flags;
        public int Reserved;
        public delegate* unmanaged[Cdecl]<nint, byte, void> Invoke;
        public BlockDescriptor* Descriptor;
    }

    [DllImport(LibObjC, EntryPoint = "objc_getClass")]
    private static extern nint ObjcGetClass([MarshalAs(UnmanagedType.LPUTF8Str)] string name);

    [DllImport(LibObjC, EntryPoint = "sel_registerName")]
    private static extern nint SelRegisterName([MarshalAs(UnmanagedType.LPUTF8Str)] string name);

    // Fixed-arity objc_msgSend overloads (required on osx-arm64; never use varargs).
    [DllImport(LibObjC, EntryPoint = "objc_msgSend")]
    private static extern nint MsgSendIntPtr(nint receiver, nint selector);

    [DllImport(LibObjC, EntryPoint = "objc_msgSend")]
    private static extern nint MsgSendIntPtr(nint receiver, nint selector, nint arg1);

    [DllImport(LibObjC, EntryPoint = "objc_msgSend")]
    private static extern void MsgSendVoid(nint receiver, nint selector, nint arg1, nint arg2);

    private static bool EnsureInitialized()
    {
        lock (Gate)
        {
            if (_initialized) return _available;
            _initialized = true;

            if (!OperatingSystem.IsMacOS()) return false;
            if (!NativeLibrary.TryLoad(FoundationFramework, out _)) return false;
            if (!NativeLibrary.TryLoad(AvFoundationFramework, out var avf)) return false;
            if (!NativeLibrary.TryLoad(LibSystem, out var libSystem)) return false;

            // Calling requestAccessForMediaType: without NSMicrophoneUsageDescription
            // in Info.plist triggers a fatal SIGABRT, so guard non-bundled runs.
            if (!HasUsageDescription()) return false;

            var nsAvCaptureDevice = ObjcGetClass("AVCaptureDevice");
            var selAuthStatus = SelRegisterName("authorizationStatusForMediaType:");
            var selRequestAccess = SelRegisterName("requestAccessForMediaType:completionHandler:");
            if (nsAvCaptureDevice == 0 || selAuthStatus == 0 || selRequestAccess == 0) return false;

            // AVMediaTypeAudio is `extern NSString * const AVMediaTypeAudio;` -> dereference once.
            if (!NativeLibrary.TryGetExport(avf, "AVMediaTypeAudio", out var mediaTypeSym)) return false;
            var avMediaTypeAudio = Marshal.ReadIntPtr(mediaTypeSym);
            if (avMediaTypeAudio == 0) return false;

            // _NSConcreteGlobalBlock IS the block isa class object -> do NOT dereference.
            if (!NativeLibrary.TryGetExport(libSystem, "_NSConcreteGlobalBlock", out var globalBlockIsa)) return false;

            var descriptor = (BlockDescriptor*)NativeMemory.AllocZeroed((nuint)sizeof(BlockDescriptor));
            descriptor->Reserved = 0;
            descriptor->Size = (nuint)sizeof(BlockLiteral);

            var block = (BlockLiteral*)NativeMemory.AllocZeroed((nuint)sizeof(BlockLiteral));
            block->Isa = globalBlockIsa;
            block->Flags = BlockIsGlobal;
            block->Reserved = 0;
            block->Invoke = &OnAccessCompleted;
            block->Descriptor = descriptor;

            _avCaptureDeviceClass = nsAvCaptureDevice;
            _selAuthStatus = selAuthStatus;
            _selRequestAccess = selRequestAccess;
            _avMediaTypeAudio = avMediaTypeAudio;
            _completionBlock = block;
            _available = true;
            return true;
        }
    }

    private static bool HasUsageDescription()
    {
        var nsBundleClass = ObjcGetClass("NSBundle");
        var nsStringClass = ObjcGetClass("NSString");
        var selMainBundle = SelRegisterName("mainBundle");
        var selObjectForKey = SelRegisterName("objectForInfoDictionaryKey:");
        var selStringWithUtf8 = SelRegisterName("stringWithUTF8String:");
        if (nsBundleClass == 0 || nsStringClass == 0 || selMainBundle == 0 || selObjectForKey == 0 || selStringWithUtf8 == 0)
            return false;

        var bundle = MsgSendIntPtr(nsBundleClass, selMainBundle);
        if (bundle == 0) return false;

        nint key;
        fixed (byte* utf8 = "NSMicrophoneUsageDescription\0"u8)
            key = MsgSendIntPtr(nsStringClass, selStringWithUtf8, (nint)utf8);
        if (key == 0) return false;

        return MsgSendIntPtr(bundle, selObjectForKey, key) != 0;
    }

    public static MacMicStatus GetStatus()
    {
        if (!OperatingSystem.IsMacOS()) return MacMicStatus.Authorized;
        if (!EnsureInitialized()) return MacMicStatus.Authorized;

        var raw = MsgSendIntPtr(_avCaptureDeviceClass, _selAuthStatus, _avMediaTypeAudio);
        return raw is >= 0 and <= 3 ? (MacMicStatus)raw : MacMicStatus.Authorized;
    }

    public static Task<bool> EnsureAccessAsync()
    {
        if (!OperatingSystem.IsMacOS()) return Task.FromResult(true);
        if (!EnsureInitialized()) return Task.FromResult(true);

        var status = GetStatus();
        if (status == MacMicStatus.Authorized) return Task.FromResult(true);
        if (status is MacMicStatus.Denied or MacMicStatus.Restricted) return Task.FromResult(false);

        TaskCompletionSource<bool> tcs;
        bool shouldRequest;
        lock (Gate)
        {
            if (_pending is not null)
            {
                tcs = _pending;
                shouldRequest = false;
            }
            else
            {
                tcs = new TaskCompletionSource<bool>(TaskCreationOptions.RunContinuationsAsynchronously);
                _pending = tcs;
                shouldRequest = true;
            }
        }

        if (shouldRequest)
            MsgSendVoid(_avCaptureDeviceClass, _selRequestAccess, _avMediaTypeAudio, (nint)_completionBlock);

        return tcs.Task;
    }

    [UnmanagedCallersOnly(CallConvs = [typeof(CallConvCdecl)])]
    private static void OnAccessCompleted(nint block, byte granted)
    {
        TaskCompletionSource<bool>? tcs;
        lock (Gate)
        {
            tcs = _pending;
            _pending = null;
        }
        tcs?.TrySetResult(granted != 0);
    }
}
