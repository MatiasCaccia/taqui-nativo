; Instalador de Taquí para Windows, por usuario y sin permisos de administrador.
;   ISCC /DPaquete=<carpeta con taqui.exe y Qt desplegado> /DVersion=<x.y.z> /DLicencias=<carpeta> /O<salida> taqui.iss
; Sin firma: SmartScreen avisa de un editor desconocido. FFmpeg no viaja adentro (igual que en el AppImage): hace falta en el PATH.
; Los motores, los modelos y las reuniones viven en la carpeta del usuario, no en la de instalación: desinstalar no los toca.
#ifndef Paquete
  #error Falta /DPaquete=<carpeta del paquete>
#endif
#ifndef Version
  #define Version "0.0.0"
#endif
#ifndef Licencias
  #define Licencias "..\..\licencias"
#endif

[Setup]
AppId={{6E0B5C1A-3D5F-4B6C-9B53-7A1D2C1F4E90}
AppName=Taquí
AppVersion={#Version}
AppVerName=Taquí {#Version}
DefaultDirName={autopf}\Taqui
DefaultGroupName=Taquí
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
OutputBaseFilename=Taqui-{#Version}-x64-instalador
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
UninstallDisplayName=Taquí {#Version}
UninstallDisplayIcon={app}\taqui.exe
CloseApplications=yes

[Languages]
Name: "es"; MessagesFile: "compiler:Languages\Spanish.isl"

[Files]
Source: "{#Paquete}\*"; DestDir: "{app}"; Excludes: "*.pdb"; Flags: recursesubdirs createallsubdirs ignoreversion
Source: "{#Licencias}\*.txt"; DestDir: "{app}\licencias"; Flags: ignoreversion

[Icons]
Name: "{autoprograms}\Taquí"; Filename: "{app}\taqui.exe"

[Run]
Filename: "{app}\taqui.exe"; Description: "Abrir Taquí"; Flags: nowait postinstall skipifsilent
