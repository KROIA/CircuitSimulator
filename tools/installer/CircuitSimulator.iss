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
; choice there (for the user who runs the installer). The value and the data folder are kept on uninstall: they belong
; to the user. An upgrade skips the page and keeps the value.
;
; Examples (T-168, D-059, I-053, T-222): the installer does not write into the data folder. At every start the app
; syncs <data folder>\Examples (AppFolders::provideExamples): new examples are copied, an example the user did not
; change (its hash is the one last copied or one a release shipped, knownExampleHashes) is updated, one the user
; changed or deleted is kept as it is. Its source: an all-users install puts the example projects as read-only
; templates in {commonappdata}\CircuitSimulator\Examples (%ProgramData%; removed on uninstall); a per-user install has
; none, and the app takes its built-in examples (the same files). Up to v0.5.1 the installer copied the examples into
; the data folder itself (ignoreversion), which overwrote the user's changes; since T-222 only the app copies them.
;
; Upgrade in place (T-222): the AppId below never changes, so a newer Setup finds the previous install: it reuses its
; program folder, install mode (per user / all users), Start menu group and tasks (the desktop icon, the association),
; and rewrites its one uninstall entry. [InstallDelete] removes what older versions shipped and this one does not.
; While CircuitSim.exe runs it holds the mutex CircuitSimulatorAppMutex (AppMutex below; never rename it): Setup asks
; to close it. CircuitSimCli.exe holds no mutex (scripts may run it for long, and a stray CLI run would block every
; upgrade); a running CLI is found by the Restart Manager (CloseApplications), as its exe is in {app}.
; Manual upgrade test: tools\installer\UPGRADE_TEST.md.
;
; Update check (T-223): the installed app downloads CircuitSim-Setup-<version>.exe of the latest GitHub release, checks
; it against CircuitSim-Setup-<version>.exe.sha256 (make_installer.bat writes it next to the Setup) and runs it with
; /SILENT /CLOSEAPPLICATIONS /RELAUNCH, then quits. The TLS backend tls\qschannelbackend.dll comes with the portable
; folder.
;
; Relaunch (T-237): /RELAUNCH is this Setup's own switch (Setup ignores switches it does not know; the [Code] function
; RelaunchRequested looks for it). With it, the second [Run] entry (no postinstall flag) starts the new CircuitSim.exe
; once the files are installed, also in silent mode (no skipifsilent), without waiting (nowait), as the user who
; started Setup (runasoriginaluser: not elevated after an all-users install). Without it nothing starts by itself: an
; interactive install keeps the unticked "Launch Circuit Simulator" box of its last page, a silent install starts
; nothing. RestartApplications is not used for this: the app quits by itself before Setup runs, so the Restart Manager
; has nothing to restart, and it would act on interactive installs too.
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
#if !FileExists(SourceDir + "\tls\qschannelbackend.dll")
  #error The portable folder has no tls\qschannelbackend.dll (HTTPS of the update check, T-223). Run tools\make_portable.bat again.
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
; Upgrade in place (T-222): the previous install's folder, install mode, group and tasks (these are Inno's defaults,
; spelled out so they are not changed by accident); the folder page is skipped when a previous install is found.
UsePreviousAppDir=yes
UsePreviousPrivileges=yes
UsePreviousGroup=yes
UsePreviousTasks=yes
DisableDirPage=auto
; A running CircuitSim.exe (apps\CircuitSim\main.cpp holds both mutexes; Global\ is seen across sessions): Setup asks
; to close it. Files in use in {app} (also a running CircuitSimCli.exe) are found by the Restart Manager, which offers
; to close those programs; they are not restarted (the last page offers to start the app).
AppMutex=CircuitSimulatorAppMutex,Global\CircuitSimulatorAppMutex
CloseApplications=yes
RestartApplications=no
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
en.DataFolderText=The Open and Save dialogs of Circuit Simulator start in this folder, and Circuit Simulator copies the example projects to its subfolder Examples. Example projects you changed are kept. Settings, group General, can choose another folder later.
en.AssocTask=Open .csim project files with Circuit Simulator
en.ProjectFileType=Circuit Simulator project
de.DataFolderCaption=Datenordner
de.DataFolderDescription=Wo sollen Ihre Projekte und die Beispielprojekte liegen?
de.DataFolderText=Die Dialoge Öffnen und Speichern von Circuit Simulator beginnen in diesem Ordner, und Circuit Simulator kopiert die Beispielprojekte in seinen Unterordner Examples. Beispielprojekte, die Sie geändert haben, bleiben erhalten. Später kann in den Einstellungen, Gruppe Allgemein, ein anderer Ordner gewählt werden.
de.AssocTask=.csim-Projektdateien mit Circuit Simulator öffnen
de.ProjectFileType=Circuit-Simulator-Projekt

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked
Name: "assoc"; Description: "{cm:AssocTask}"

[Files]
; The program: the portable folder without the portable marker (the installed app uses the user folders) and without
; Data (the data folder is the user's choice).
Source: "{#SourceDir}\*"; DestDir: "{app}"; Excludes: "\portable,\Data"; Flags: ignoreversion recursesubdirs createallsubdirs
; No example copy into the data folder (T-222): the app copies the examples at its start and keeps the user's changes
; (see the top). All users: the example projects as read-only templates the app copies from (T-168). Removed on
; uninstall.
Source: "{#SourceDir}\Data\Examples\*.csim"; DestDir: "{commonappdata}\CircuitSimulator\Examples"; Attribs: readonly; Flags: ignoreversion overwritereadonly uninsremovereadonly; Check: IsAdminInstallMode

[InstallDelete]
; T-222: what older versions put in {app} and this one does not ship; run before the files are installed. Derived by
; comparing the portable folders of v0.1.0 to v0.5.1 (their make_portable.cmake) with the current one:
; styles\qmodernwindowsstyle.dll was shipped up to v0.5.1 (T-214 dropped the style plugins: the app uses the built-in
; Fusion style). licenses\ is generated anew for every build (README.txt plus a text per component),
; so it is cleared and installed again: no licence text of a removed or renamed component is left.
Type: filesandordirs; Name: "{app}\styles"
Type: filesandordirs; Name: "{app}\licenses"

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
; T-237: the app's update (/RELAUNCH, see the top) starts the new version again.
Filename: "{app}\{#AppExe}"; Flags: nowait runasoriginaluser; Check: RelaunchRequested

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

// T-237: /RELAUNCH on the command line (the app's update passes it): start the app again when the install is done.
function RelaunchRequested(): Boolean;
var
	I: Integer;
begin
	Result := False;
	for I := 1 to ParamCount do
		if CompareText(ParamStr(I), '/RELAUNCH') = 0 then
		begin
			Result := True;
			Exit;
		end;
end;

function GetDataFolder(Param: String): String;
begin
	Result := RemoveBackslashUnlessRoot(Trim(DataFolderPage.Values[0]));
end;

// An upgrade (T-222: a previous install was found, so the folder page is skipped too) keeps the data folder the app
// already uses: the page is skipped when the registry value exists.
function ShouldSkipPage(PageID: Integer): Boolean;
var
	Value: String;
begin
	Result := (PageID = DataFolderPage.ID) and (WizardForm.PrevAppDir <> '')
		and RegQueryStringValue(HKCU, 'Software\CircuitSimulator', 'DataFolder', Value) and (Trim(Value) <> '');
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
