#define MyAppName "Blazium Engine"
#define MyAppVersion "4.3"
#define MyAppPublisher "Blazium Engine contributors"
#define MyAppURL "https://blazium.app/"
#define MyAppExeName "blazium.exe"

[Setup]
AppId={{60D07AAA-400E-40F5-B073-A796C34D9D78}
AppName={#MyAppName}
AppVersion={#MyAppVersion}
; Don't add "version {version}" to the installed app name in the Add/Remove Programs
; dialog as it's redundant with the Version field in that same dialog.
AppVerName={#MyAppName}
AppPublisher={#MyAppPublisher}
AppPublisherURL={#MyAppURL}
AppSupportURL={#MyAppURL}
AppUpdatesURL={#MyAppURL}
AppComments=Blazium Engine editor
ChangesEnvironment=yes
ChangesAssociations=yes
DefaultDirName={localappdata}\Blazium
DefaultGroupName=Blazium Engine
AllowNoIcons=yes
UninstallDisplayIcon={app}\{#MyAppExeName}
#ifdef App32Bit
  OutputBaseFilename=blazium-setup-x86
#else
  OutputBaseFilename=blazium-setup-x86_64
  ArchitecturesAllowed=x64
  ArchitecturesInstallIn64BitMode=x64
#endif
Compression=lzma
SolidCompression=yes
PrivilegesRequired=lowest

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked
Name: "modifypath"; Description: "Add Blazium to PATH environment variable"
Name: "associateblazium"; Description: "Associate .blazium project files with Blazium Engine"; GroupDescription: "{cm:AdditionalIcons}"

[Registry]
Root: HKA; Subkey: "Software\Classes\.blazium"; ValueType: string; ValueName: ""; ValueData: "Blazium.Project"; Flags: uninsdeletevalue; Tasks: associateblazium
Root: HKA; Subkey: "Software\Classes\Blazium.Project"; ValueType: string; ValueName: ""; ValueData: "Blazium Project"; Flags: uninsdeletekey; Tasks: associateblazium
Root: HKA; Subkey: "Software\Classes\Blazium.Project\DefaultIcon"; ValueType: string; ValueName: ""; ValueData: "{app}\{#MyAppExeName},0"; Tasks: associateblazium
Root: HKA; Subkey: "Software\Classes\Blazium.Project\shell\open\command"; ValueType: string; ValueName: ""; ValueData: """{app}\{#MyAppExeName}"" --editor ""%1"""; Tasks: associateblazium

[Files]
Source: "{#MyAppExeName}"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{group}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"
Name: "{commondesktop}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"; Tasks: desktopicon

[Run]
Filename: "{app}\{#MyAppExeName}"; Description: "{cm:LaunchProgram,{#StringChange(MyAppName, '&', '&&')}}"; Flags: nowait postinstall skipifsilent

[Code]
const
    ModPathName = 'modifypath';
    ModPathType = 'user';

function ModPathDir(): TArrayOfString;
begin
    setArrayLength(Result, 1)
    Result[0] := ExpandConstant('{app}');
end;

#include "modpath.pas"
