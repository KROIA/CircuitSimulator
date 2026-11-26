; CircuitSimulator.iss
; Inno Setup 6 script of the Circuit Simulator installer (T-148, D-057).
;
; Built from the finished portable folder (tools\make_portable.bat): it installs everything in it except the
; `portable` marker and the `Data` folder; its LICENSE.txt (MIT) is the licence page of the wizard. Run through
; tools\make_installer.bat, which builds the portable folder, reads the version from LIBRARY_VERSION in CMakeLists.txt
; and calls ISCC:
;   ISCC /DAppVersion=0.3.0 /DSourceDir=<portable folder> /DOutputDir=<folder> tools\installer\CircuitSimulator.iss
; Output: CircuitSim-Setup-<version>.exe.
;
; Install mode: per user by default ({autopf} = %LOCALAPPDATA%\Programs, registry under HKCU); the first page offers
; "install for all users" to an administrator (then {autopf} = Program Files, the file association under HKLM).
;
; Data folder: a wizard page after the program folder. Default: the value the app reads,
; HKCU\Software\CircuitSimulator\DataFolder, when it exists, else Documents\CircuitSimulator. The installer writes the
; choice there (for the user who runs the installer) and copies the example projects to <data folder>\Examples. The
; value, the data folder and the examples are kept on uninstall: they belong to the user.
;
; Other users of an all-users install (T-168, D-059): the install also puts the example projects as read-only
; templates in {commonappdata}\CircuitSimulator\Examples (%ProgramData%). At every start the app syncs a user's
; <data folder>\Examples with the templates: new and updated ones, the user's changes kept (AppFolders::provideExamples,
; I-053). The templates
; belong to the program and are removed on uninstall. A per-user install has no templates (the app falls back to its
; built-in examples).
;
; Silent install: /VERYSILENT /SUPPRESSMSGBOXES [/CURRENTUSER | /ALLUSERS] [/DIR="<program folder>"]
;   [/TASKS="desktopicon,assoc"] [/NOICONS] [/DATAFOLDER="<data folder>"]. /DATAFOLDER overrides the default of the
;   data folder page; /NOICONS leaves out the Start menu shortcut.

#ifndef AppVersion
  #error Pass the version: ISCC /DAppVersion=<x.y.z> (tools\make_installer.bat reads it from CMakeLists.txt)
#endif
#ifndef SourceDir
  #define SourceDir SourcePath + "..\..\build\portable\x64-Release\CircuitSim-" + AppVersion
#endif
#ifndef OutputDir
  #define OutputDir SourcePath + "..\..\build\installer"
#endif
#if !FileExists(SourceDir + "\CircuitSim.exe")
  #error The portable folder is missing or incomplete (no CircuitSim.exe). Run tools\make_portable.bat first.
#endif
#if !FileExists(SourceDir + "\LICENSE.txt")
  #error The portable folder has no LICENSE.txt (the licence page). Check that LICENSE exists and run tools\make_portable.bat again.
#endif

#define AppName "Circuit Simulator"
#define AppExe "CircuitSim.exe"
#define ProgId "CircuitSimulator.Project"
#define RootDir SourcePath + "..\.."

[Setup]
; The AppId identifies the installation for updates and the uninstaller: never change it.
AppId={{A6F29F5E-FE14-4EB3-8505-8D894BB58D7C}
AppName={#AppName}
AppVersion={#AppVersion}
AppVerName={#AppName} {#AppVersion}
AppPublisher=Alex Krieg
AppCopyright=Copyright (C) 2026 Alex Krieg
VersionInfoVersion={#AppVersion}
VersionInfoProductName={#AppName}
DefaultDirName={autopf}\CircuitSimulator
DefaultGroupName={#AppName}
DisableProgramGroupPage=yes
; /NOICONS (silent tests) skips the Start menu shortcut.
AllowNoIcons=yes
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog
; The data folder value is written to HKCU also in an all-users install (for the user who installs).
UsedUserAreasWarning=no
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0
; The licence page (T-169): the MIT licence as shipped in the portable folder (LICENSE.txt, a copy of the repository's
; LICENSE); the wizard shows it in English and German with the standard texts of Default.isl / German.isl.
LicenseFile={#SourceDir}\LICENSE.txt
SetupIconFile={#RootDir}\apps\CircuitSim\AppIcon.ico
UninstallDisplayIcon={app}\{#AppExe}
UninstallDisplayName={#AppName} {#AppVersion}
OutputDir={#OutputDir}
OutputBaseFilename=CircuitSim-Setup-{#AppVersion}
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern
ChangesAssociations=yes
ShowLanguageDialog=auto

[Languages]
Name: "en"; MessagesFile: "compiler:Default.isl"
Name: "de"; MessagesFile: "compiler:Languages\German.isl"

[CustomMessages]
en.DataFolderCaption=Data folder
en.DataFolderDescription=Where should your projects and the example projects be kept?
en.DataFolderText=The Open and Save dialogs of Circuit Simulator start in this folder, and the example projects are copied to its subfolder Examples. Existing files there are kept. Settings, group General, can choose another folder later.
en.AssocTask=Open .csim project files with Circuit Simulator
en.ProjectFileType=Circuit Simulator project
de.DataFolderCaption=Datenordner
de.DataFolderDescription=Wo sollen Ihre Projekte und die Beispielprojekte liegen?
de.DataFolderText=Die Dialoge Öffnen und Speichern von Circuit Simulator beginnen in diesem Ordner, und die Beispielprojekte werden in seinen Unterordner Examples kopiert. Vorhandene Dateien dort bleiben erhalten. Später kann in den Einstellungen, Gruppe Allgemein, ein anderer Ordner gewählt werden.
de.AssocTask=.csim-Projektdateien mit Circuit Simulator öffnen
de.ProjectFileType=Circuit-Simulator-Projekt

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked
Name: "assoc"; Description: "{cm:AssocTask}"

[Files]
; The program: the portable folder without the portable marker (the installed app uses the user folders) and without
; Data (the data folder is the user's choice).
Source: "{#SourceDir}\*"; DestDir: "{app}"; Excludes: "\portable,\Data"; Flags: ignoreversion recursesubdirs createallsubdirs
; The example projects: the shipped files are replaced by this version's copies; other files in Examples are not
; touched. Kept on uninstall.
Source: "{#SourceDir}\Data\Examples\*.csim"; DestDir: "{code:GetDataFolder}\Examples"; Flags: ignoreversion uninsneveruninstall
; All users: the same files as read-only templates for the other users' first start (T-168). Removed on uninstall.
Source: "{#SourceDir}\Data\Examples\*.csim"; DestDir: "{commonappdata}\CircuitSimulator\Examples"; Attribs: readonly; Flags: ignoreversion overwritereadonly uninsremovereadonly; Check: IsAdminInstallMode

[Dirs]
Name: "{code:GetDataFolder}"; Flags: uninsneveruninstall
; Removed on uninstall when empty.
Name: "{commonappdata}\CircuitSimulator"; Check: IsAdminInstallMode

[Registry]
; The data folder of the app (AppFolders::registryDataFolder). Only this value is written; the other values and subkeys
; of the key (the app's own settings) are not touched. Kept on uninstall (no uninsdelete flag).
Root: HKCU; Subkey: "Software\CircuitSimulator"; ValueType: string; ValueName: "DataFolder"; ValueData: "{code:GetDataFolder}"
; File association (task assoc): HKA is HKCU\Software\Classes for a per-user install, HKLM for all users.
Root: HKA; Subkey: "Software\Classes\.csim\OpenWithProgids"; ValueType: string; ValueName: "{#ProgId}"; ValueData: ""; Flags: uninsdeletevalue; Tasks: assoc
Root: HKA; Subkey: "Software\Classes\.csim"; ValueType: string; ValueName: ""; ValueData: "{#ProgId}"; Flags: uninsdeletevalue; Tasks: assoc
Root: HKA; Subkey: "Software\Classes\{#ProgId}"; ValueType: string; ValueName: ""; ValueData: "{cm:ProjectFileType}"; Flags: uninsdeletekey; Tasks: assoc
Root: HKA; Subkey: "Software\Classes\{#ProgId}\DefaultIcon"; ValueType: string; ValueName: ""; ValueData: "{app}\{#AppExe},0"; Tasks: assoc
Root: HKA; Subkey: "Software\Classes\{#ProgId}\shell\open\command"; ValueType: string; ValueName: ""; ValueData: """{app}\{#AppExe}"" ""%1"""; Tasks: assoc
Root: HKA; Subkey: "Software\Classes\Applications\{#AppExe}\SupportedTypes"; ValueType: string; ValueName: ".csim"; ValueData: ""; Flags: uninsdeletekey; Tasks: assoc

[Icons]
Name: "{autoprograms}\{#AppName}"; Filename: "{app}\{#AppExe}"; Check: not WizardNoIcons
Name: "{autodesktop}\{#AppName}"; Filename: "{app}\{#AppExe}"; Tasks: desktopicon

[Run]
Filename: "{app}\{#AppExe}"; Description: "{cm:LaunchProgram,{#AppName}}"; Flags: nowait postinstall skipifsilent unchecked

[Code]
var
	DataFolderPage: TInputDirWizardPage;

// The default of the data folder page: /DATAFOLDER=, else the value the app reads (an earlier install or a manual
// setting), else Documents\CircuitSimulator.
function DefaultDataFolder(): String;
var
	Value: String;
begin
	Result := Trim(ExpandConstant('{param:DATAFOLDER}'));
	if Result <> '' then
		Exit;
	if RegQueryStringValue(HKCU, 'Software\CircuitSimulator', 'DataFolder', Value) and (Trim(Value) <> '') then
		Result := Trim(Value)
	else
		Result := ExpandConstant('{userdocs}\CircuitSimulator');
end;

procedure InitializeWizard();
begin
	DataFolderPage := CreateInputDirPage(wpSelectDir, CustomMessage('DataFolderCaption'),
		CustomMessage('DataFolderDescription'), CustomMessage('DataFolderText'), False, '');
	DataFolderPage.Add('');
	DataFolderPage.Values[0] := DefaultDataFolder();
end;

function GetDataFolder(Param: String): String;
begin
	Result := RemoveBackslashUnlessRoot(Trim(DataFolderPage.Values[0]));
end;

function NextButtonClick(CurPageID: Integer): Boolean;
begin
	Result := True;
	if (CurPageID = DataFolderPage.ID) and (GetDataFolder('') = '') then
	begin
		MsgBox(SetupMessage(msgInvalidPath), mbError, MB_OK);
		Result := False;
	end;
end;
