/*
 * Minimal, self-contained UEFI definitions for L5pRgbDxe.
 * Only what this driver needs; layouts follow the UEFI 2.x spec.
 * Built with clang --target=x86_64-unknown-windows, so the default
 * calling convention is already the MS x64 ABI that UEFI uses.
 */
#ifndef L5P_EFI_H
#define L5P_EFI_H

typedef unsigned char      UINT8;
typedef unsigned short     UINT16;
typedef unsigned int       UINT32;
typedef unsigned long long UINT64;
typedef int                INT32;
typedef long long          INT64;
typedef UINT64             UINTN;
typedef UINT16             CHAR16;
typedef UINT8              BOOLEAN;
typedef void               VOID;
typedef UINTN              EFI_STATUS;
typedef VOID              *EFI_HANDLE;
typedef VOID              *EFI_EVENT;

#define EFIAPI
#define TRUE  1
#define FALSE 0
#define NULL  ((VOID *)0)

#define EFI_ERROR_BIT        0x8000000000000000ULL
#define EFIERR(a)            (EFI_ERROR_BIT | (a))
#define EFI_ERROR(s)         (((INT64)(s)) < 0)
#define EFI_SUCCESS          0
#define EFI_INVALID_PARAMETER EFIERR(2)
#define EFI_NOT_FOUND        EFIERR(14)
#define EFI_DEVICE_ERROR     EFIERR(7)

typedef struct { UINT32 Data1; UINT16 Data2; UINT16 Data3; UINT8 Data4[8]; } EFI_GUID;

typedef struct {
  UINT64 Signature;
  UINT32 Revision;
  UINT32 HeaderSize;
  UINT32 CRC32;
  UINT32 Reserved;
} EFI_TABLE_HEADER;

/* ---- Simple text output (only OutputString is used) ---- */
typedef struct _EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL;
struct _EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL {
  VOID       *Reset;
  EFI_STATUS (EFIAPI *OutputString)(EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *This, CHAR16 *String);
  VOID       *TestString;
  EFI_STATUS (EFIAPI *QueryMode)(EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *This, UINTN ModeNumber, UINTN *Columns, UINTN *Rows);
  VOID       *SetMode;
  EFI_STATUS (EFIAPI *SetAttribute)(EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *This, UINTN Attribute);
  EFI_STATUS (EFIAPI *ClearScreen)(EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *This);
  EFI_STATUS (EFIAPI *SetCursorPosition)(EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *This, UINTN Column, UINTN Row);
  EFI_STATUS (EFIAPI *EnableCursor)(EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *This, BOOLEAN Visible);
  VOID       *Mode;
};

/* ---- Simple text input ---- */
typedef struct { UINT16 ScanCode; CHAR16 UnicodeChar; } EFI_INPUT_KEY;
typedef struct _EFI_SIMPLE_TEXT_INPUT_PROTOCOL EFI_SIMPLE_TEXT_INPUT_PROTOCOL;
struct _EFI_SIMPLE_TEXT_INPUT_PROTOCOL {
  EFI_STATUS (EFIAPI *Reset)(EFI_SIMPLE_TEXT_INPUT_PROTOCOL *This, BOOLEAN ExtendedVerification);
  EFI_STATUS (EFIAPI *ReadKeyStroke)(EFI_SIMPLE_TEXT_INPUT_PROTOCOL *This, EFI_INPUT_KEY *Key);
  EFI_EVENT  WaitForKey;
};

#define SCAN_UP    0x01
#define SCAN_DOWN  0x02
#define SCAN_RIGHT 0x03
#define SCAN_LEFT  0x04
#define SCAN_ESC   0x17
#define SCAN_HOME  0x05
#define SCAN_END   0x06
#define SCAN_INSERT 0x07
#define SCAN_DELETE 0x08
#define SCAN_PAGE_UP   0x09
#define SCAN_PAGE_DOWN 0x0A
#define SCAN_F1    0x0B   /* F1..F10 are 0x0B..0x14 */
#define SCAN_F11   0x15
#define SCAN_F12   0x16
#define CHAR_BACKSPACE       0x0008
#define CHAR_CARRIAGE_RETURN 0x000D

#define EFI_BLACK        0x00
#define EFI_BLUE         0x01
#define EFI_GREEN        0x02
#define EFI_CYAN         0x03
#define EFI_RED          0x04
#define EFI_MAGENTA      0x05
#define EFI_BROWN        0x06
#define EFI_LIGHTGRAY    0x07
#define EFI_DARKGRAY     0x08
#define EFI_LIGHTBLUE    0x09
#define EFI_LIGHTGREEN   0x0A
#define EFI_LIGHTCYAN    0x0B
#define EFI_LIGHTRED     0x0C
#define EFI_LIGHTMAGENTA 0x0D
#define EFI_YELLOW       0x0E
#define EFI_WHITE        0x0F
#define EFI_TEXT_ATTR(f, b) ((f) | ((b) << 4))

/* ---- Runtime services (variables only) ---- */
#define EFI_VARIABLE_NON_VOLATILE       0x00000001
#define EFI_VARIABLE_BOOTSERVICE_ACCESS 0x00000002
#define EFI_VARIABLE_RUNTIME_ACCESS     0x00000004

typedef struct {
  EFI_TABLE_HEADER Hdr;
  VOID *GetTime;
  VOID *SetTime;
  VOID *GetWakeupTime;
  VOID *SetWakeupTime;
  VOID *SetVirtualAddressMap;
  VOID *ConvertPointer;
  EFI_STATUS (EFIAPI *GetVariable)(CHAR16 *VariableName, EFI_GUID *VendorGuid, UINT32 *Attributes,
                                   UINTN *DataSize, VOID *Data);
  VOID *GetNextVariableName;
  EFI_STATUS (EFIAPI *SetVariable)(CHAR16 *VariableName, EFI_GUID *VendorGuid, UINT32 Attributes,
                                   UINTN DataSize, VOID *Data);
  /* remaining members unused */
} EFI_RUNTIME_SERVICES;

/* ---- Locate search type ---- */
typedef enum { AllHandles = 0, ByRegisterNotify = 1, ByProtocol = 2 } EFI_LOCATE_SEARCH_TYPE;

/* ---- Boot services ---- */
typedef struct {
  EFI_TABLE_HEADER Hdr;
  VOID *RaiseTPL;
  VOID *RestoreTPL;
  VOID *AllocatePages;
  VOID *FreePages;
  VOID *GetMemoryMap;
  EFI_STATUS (EFIAPI *AllocatePool)(UINTN PoolType, UINTN Size, VOID **Buffer);
  EFI_STATUS (EFIAPI *FreePool)(VOID *Buffer);
  EFI_STATUS (EFIAPI *CreateEvent)(UINT32 Type, UINTN NotifyTpl, VOID *NotifyFunction, VOID *NotifyContext, EFI_EVENT *Event);
  EFI_STATUS (EFIAPI *SetTimer)(EFI_EVENT Event, UINTN Type, UINT64 TriggerTime);
  EFI_STATUS (EFIAPI *WaitForEvent)(UINTN NumberOfEvents, EFI_EVENT *Event, UINTN *Index);
  VOID *SignalEvent;
  EFI_STATUS (EFIAPI *CloseEvent)(EFI_EVENT Event);
  VOID *CheckEvent;
  VOID *InstallProtocolInterface;
  VOID *ReinstallProtocolInterface;
  VOID *UninstallProtocolInterface;
  EFI_STATUS (EFIAPI *HandleProtocol)(EFI_HANDLE Handle, EFI_GUID *Protocol, VOID **Interface);
  VOID *Reserved;
  VOID *RegisterProtocolNotify;
  VOID *LocateHandle;
  VOID *LocateDevicePath;
  VOID *InstallConfigurationTable;
  VOID *LoadImage;
  VOID *StartImage;
  VOID *Exit;
  VOID *UnloadImage;
  VOID *ExitBootServices;
  VOID *GetNextMonotonicCount;
  EFI_STATUS (EFIAPI *Stall)(UINTN Microseconds);
  VOID *SetWatchdogTimer;
  EFI_STATUS (EFIAPI *ConnectController)(EFI_HANDLE ControllerHandle, EFI_HANDLE *DriverImageHandle,
                                         VOID *RemainingDevicePath, BOOLEAN Recursive);
  VOID *DisconnectController;
  VOID *OpenProtocol;
  VOID *CloseProtocol;
  VOID *OpenProtocolInformation;
  VOID *ProtocolsPerHandle;
  EFI_STATUS (EFIAPI *LocateHandleBuffer)(EFI_LOCATE_SEARCH_TYPE SearchType, EFI_GUID *Protocol,
                                          VOID *SearchKey, UINTN *NoHandles, EFI_HANDLE **Buffer);
  EFI_STATUS (EFIAPI *LocateProtocol)(EFI_GUID *Protocol, VOID *Registration, VOID **Interface);
  /* remaining members unused */
} EFI_BOOT_SERVICES;

typedef struct {
  EFI_TABLE_HEADER                 Hdr;
  CHAR16                          *FirmwareVendor;
  UINT32                           FirmwareRevision;
  EFI_HANDLE                       ConsoleInHandle;
  EFI_SIMPLE_TEXT_INPUT_PROTOCOL  *ConIn;
  EFI_HANDLE                       ConsoleOutHandle;
  EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *ConOut;
  EFI_HANDLE                       StandardErrorHandle;
  EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *StdErr;
  EFI_RUNTIME_SERVICES            *RuntimeServices;
  EFI_BOOT_SERVICES               *BootServices;
  UINTN                            NumberOfTableEntries;
  VOID                            *ConfigurationTable;
} EFI_SYSTEM_TABLE;

/* ---- Loaded image ---- */
#define EFI_LOADED_IMAGE_PROTOCOL_GUID \
  { 0x5B1B31A1, 0x9562, 0x11d2, { 0x8E, 0x3F, 0x00, 0xA0, 0xC9, 0x69, 0x72, 0x3B } }

typedef struct {
  UINT32            Revision;
  EFI_HANDLE        ParentHandle;
  EFI_SYSTEM_TABLE *SystemTable;
  EFI_HANDLE        DeviceHandle;
  VOID             *FilePath;
  VOID             *Reserved;
  UINT32            LoadOptionsSize;
  VOID             *LoadOptions;
  VOID             *ImageBase;
  UINT64            ImageSize;
  UINT32            ImageCodeType;
  UINT32            ImageDataType;
  VOID             *Unload;
} EFI_LOADED_IMAGE_PROTOCOL;

/* ---- USB I/O ---- */
#define EFI_USB_IO_PROTOCOL_GUID \
  { 0x2B2F68D6, 0x0CD2, 0x44cf, { 0x8E, 0x8B, 0xBB, 0xA2, 0x0B, 0x1B, 0x5B, 0x75 } }

typedef enum { EfiUsbDataIn = 0, EfiUsbDataOut = 1, EfiUsbNoData = 2 } EFI_USB_DATA_DIRECTION;

#pragma pack(push, 1)
typedef struct {
  UINT8  RequestType;
  UINT8  Request;
  UINT16 Value;
  UINT16 Index;
  UINT16 Length;
} EFI_USB_DEVICE_REQUEST;

typedef struct {
  UINT8  Length;
  UINT8  DescriptorType;
  UINT16 BcdUSB;
  UINT8  DeviceClass;
  UINT8  DeviceSubClass;
  UINT8  DeviceProtocol;
  UINT8  MaxPacketSize0;
  UINT16 IdVendor;
  UINT16 IdProduct;
  UINT16 BcdDevice;
  UINT8  StrManufacturer;
  UINT8  StrProduct;
  UINT8  StrSerialNumber;
  UINT8  NumConfigurations;
} EFI_USB_DEVICE_DESCRIPTOR;

typedef struct {
  UINT8 Length;
  UINT8 DescriptorType;
  UINT8 InterfaceNumber;
  UINT8 AlternateSetting;
  UINT8 NumEndpoints;
  UINT8 InterfaceClass;
  UINT8 InterfaceSubClass;
  UINT8 InterfaceProtocol;
  UINT8 Interface;
} EFI_USB_INTERFACE_DESCRIPTOR;
#pragma pack(pop)

typedef struct _EFI_USB_IO_PROTOCOL EFI_USB_IO_PROTOCOL;
struct _EFI_USB_IO_PROTOCOL {
  EFI_STATUS (EFIAPI *UsbControlTransfer)(EFI_USB_IO_PROTOCOL *This, EFI_USB_DEVICE_REQUEST *Request,
                                          EFI_USB_DATA_DIRECTION Direction, UINT32 Timeout,
                                          VOID *Data, UINTN DataLength, UINT32 *Status);
  VOID *UsbBulkTransfer;
  VOID *UsbAsyncInterruptTransfer;
  VOID *UsbSyncInterruptTransfer;
  VOID *UsbIsochronousTransfer;
  VOID *UsbAsyncIsochronousTransfer;
  EFI_STATUS (EFIAPI *UsbGetDeviceDescriptor)(EFI_USB_IO_PROTOCOL *This, EFI_USB_DEVICE_DESCRIPTOR *Desc);
  VOID *UsbGetConfigDescriptor;
  EFI_STATUS (EFIAPI *UsbGetInterfaceDescriptor)(EFI_USB_IO_PROTOCOL *This, EFI_USB_INTERFACE_DESCRIPTOR *Desc);
  VOID *UsbGetEndpointDescriptor;
  VOID *UsbGetStringDescriptor;
  VOID *UsbGetSupportedLanguages;
  VOID *UsbPortReset;
};


/* ---- Graphics output (GOP) ---- */
#define EFI_GRAPHICS_OUTPUT_PROTOCOL_GUID \
  { 0x9042a9de, 0x23dc, 0x4a38, { 0x96, 0xfb, 0x7a, 0xde, 0xd0, 0x80, 0x51, 0x6a } }

#define EfiBootServicesData  4
#define EfiBltBufferToVideo  2

typedef struct { UINT32 Red, Green, Blue, Reserved; } EFI_PIXEL_BITMASK;
typedef struct {
  UINT32            Version;
  UINT32            HorizontalResolution;
  UINT32            VerticalResolution;
  UINT32            PixelFormat;
  EFI_PIXEL_BITMASK PixelInformation;
  UINT32            PixelsPerScanLine;
} EFI_GRAPHICS_OUTPUT_MODE_INFORMATION;
typedef struct {
  UINT32                                MaxMode;
  UINT32                                Mode;
  EFI_GRAPHICS_OUTPUT_MODE_INFORMATION *Info;
  UINTN                                 SizeOfInfo;
  UINT64                                FrameBufferBase;
  UINTN                                 FrameBufferSize;
} EFI_GRAPHICS_OUTPUT_PROTOCOL_MODE;
typedef struct _EFI_GRAPHICS_OUTPUT_PROTOCOL EFI_GRAPHICS_OUTPUT_PROTOCOL;
struct _EFI_GRAPHICS_OUTPUT_PROTOCOL {
  VOID *QueryMode;
  VOID *SetMode;
  EFI_STATUS (EFIAPI *Blt)(EFI_GRAPHICS_OUTPUT_PROTOCOL *This, VOID *BltBuffer, UINT32 BltOperation,
                           UINTN SourceX, UINTN SourceY, UINTN DestinationX, UINTN DestinationY,
                           UINTN Width, UINTN Height, UINTN Delta);
  EFI_GRAPHICS_OUTPUT_PROTOCOL_MODE *Mode;
};

/* ---- Simple file system ---- */
#define EFI_SIMPLE_FILE_SYSTEM_PROTOCOL_GUID \
  { 0x964e5b22, 0x6459, 0x11d2, { 0x8e, 0x39, 0x00, 0xa0, 0xc9, 0x69, 0x72, 0x3b } }

#define EFI_FILE_MODE_READ    0x0000000000000001ULL
#define EFI_FILE_MODE_WRITE   0x0000000000000002ULL
#define EFI_FILE_MODE_CREATE  0x8000000000000000ULL
#define EFI_FILE_DIRECTORY    0x0000000000000010ULL

typedef struct _EFI_FILE_PROTOCOL EFI_FILE_PROTOCOL;
struct _EFI_FILE_PROTOCOL {
  UINT64 Revision;
  EFI_STATUS (EFIAPI *Open)(EFI_FILE_PROTOCOL *This, EFI_FILE_PROTOCOL **NewHandle, CHAR16 *FileName,
                            UINT64 OpenMode, UINT64 Attributes);
  EFI_STATUS (EFIAPI *Close)(EFI_FILE_PROTOCOL *This);
  EFI_STATUS (EFIAPI *Delete)(EFI_FILE_PROTOCOL *This);
  EFI_STATUS (EFIAPI *Read)(EFI_FILE_PROTOCOL *This, UINTN *BufferSize, VOID *Buffer);
  EFI_STATUS (EFIAPI *Write)(EFI_FILE_PROTOCOL *This, UINTN *BufferSize, VOID *Buffer);
  VOID *GetPosition;
  VOID *SetPosition;
  VOID *GetInfo;
  VOID *SetInfo;
  EFI_STATUS (EFIAPI *Flush)(EFI_FILE_PROTOCOL *This);
};

typedef struct _EFI_SIMPLE_FILE_SYSTEM_PROTOCOL EFI_SIMPLE_FILE_SYSTEM_PROTOCOL;
struct _EFI_SIMPLE_FILE_SYSTEM_PROTOCOL {
  UINT64 Revision;
  EFI_STATUS (EFIAPI *OpenVolume)(EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *This, EFI_FILE_PROTOCOL **Root);
};

/* Directory entries read from a directory handle. */
typedef struct {
  UINT64 Size;
  UINT64 FileSize;
  UINT64 PhysicalSize;
  UINT8  Times[48];     /* CreateTime, LastAccessTime, ModificationTime (3 x EFI_TIME) */
  UINT64 Attribute;
  CHAR16 FileName[1];
} EFI_FILE_INFO;

/* ---- Pointers (mouse, trackpad, touch) ---- */
#define EFI_SIMPLE_POINTER_PROTOCOL_GUID \
  { 0x31878c87, 0x0b75, 0x11d5, { 0x9a, 0x4f, 0x00, 0x90, 0x27, 0x3f, 0xc1, 0x4d } }
#define EFI_ABSOLUTE_POINTER_PROTOCOL_GUID \
  { 0x8D59D32B, 0xC655, 0x4AE9, { 0x9B, 0x15, 0xF2, 0x59, 0x04, 0x99, 0x2A, 0x43 } }

#define EVT_TIMER      0x80000000u
#define TimerPeriodic  1
#define TimerRelative  2
#define TimerCancel    0
#define EVT_NOTIFY_SIGNAL 0x00000200u
#define EVT_SIGNAL_EXIT_BOOT_SERVICES 0x00000201u
#define TPL_CALLBACK   8

typedef struct { UINT64 ResolutionX, ResolutionY, ResolutionZ; BOOLEAN LeftButton, RightButton; } EFI_SIMPLE_POINTER_MODE;
typedef struct { INT32 RelativeMovementX, RelativeMovementY, RelativeMovementZ; BOOLEAN LeftButton, RightButton; } EFI_SIMPLE_POINTER_STATE;
typedef struct _EFI_SIMPLE_POINTER_PROTOCOL EFI_SIMPLE_POINTER_PROTOCOL;
struct _EFI_SIMPLE_POINTER_PROTOCOL {
  EFI_STATUS (EFIAPI *Reset)(EFI_SIMPLE_POINTER_PROTOCOL *This, BOOLEAN ExtendedVerification);
  EFI_STATUS (EFIAPI *GetState)(EFI_SIMPLE_POINTER_PROTOCOL *This, EFI_SIMPLE_POINTER_STATE *State);
  EFI_EVENT                   WaitForInput;
  EFI_SIMPLE_POINTER_MODE    *Mode;
};

typedef struct {
  UINT64 AbsoluteMinX, AbsoluteMinY, AbsoluteMinZ, AbsoluteMaxX, AbsoluteMaxY, AbsoluteMaxZ;
  UINT32 Attributes;
} EFI_ABSOLUTE_POINTER_MODE;
typedef struct { UINT64 CurrentX, CurrentY, CurrentZ; UINT32 ActiveButtons; } EFI_ABSOLUTE_POINTER_STATE;
typedef struct _EFI_ABSOLUTE_POINTER_PROTOCOL EFI_ABSOLUTE_POINTER_PROTOCOL;
struct _EFI_ABSOLUTE_POINTER_PROTOCOL {
  EFI_STATUS (EFIAPI *Reset)(EFI_ABSOLUTE_POINTER_PROTOCOL *This, BOOLEAN ExtendedVerification);
  EFI_STATUS (EFIAPI *GetState)(EFI_ABSOLUTE_POINTER_PROTOCOL *This, EFI_ABSOLUTE_POINTER_STATE *State);
  EFI_EVENT                   WaitForInput;
  EFI_ABSOLUTE_POINTER_MODE  *Mode;
};

#endif
