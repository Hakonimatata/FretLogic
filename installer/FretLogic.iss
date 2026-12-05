; FretLogic installer (Inno Setup 6.7+). Built by tools/package.sh, which passes:
;   /DAppVersion=0.3.0  /DSourceDir=<dist\FretLogic>  /DOutputDir=<dist>
; Result: dist\FretLogic-Setup-<version>.exe - one file with the program, the note models,
; the sampled guitars and the licences. It installs per user without administrator rights
; (the user can choose "all users" in the first dialog), adds a Start-menu entry, an
; optional desktop icon, the .fretlogic file type and "Open with" for audio files, and a
; normal uninstaller in Settings > Apps.

#ifndef AppVersion
  #define AppVersion "0.0.0"
#endif
#ifndef SourceDir
  #define SourceDir "..\dist\FretLogic"
#endif
#ifndef OutputDir
  #define OutputDir "..\dist"
#endif
#define AppName "FretLogic"
#define AppExe "FretLogic.exe"
#define Art "..\resources\installer"

[Setup]
; Never change AppId: Windows uses it to recognise an upgrade of the same program.
AppId={{8F3C2B71-5A4E-4D6B-9C1E-2F7A9D3E6B40}
AppName={#AppName}
AppVersion={#AppVersion}
AppVerName={#AppName} {#AppVersion}
AppPublisher={#AppName}
AppComments=Guitar transcription and tab studio
AppCopyright=FretLogic
VersionInfoVersion={#AppVersion}
VersionInfoDescription={#AppName} Setup
DefaultDirName={autopf}\{#AppName}
DefaultGroupName={#AppName}
DisableProgramGroupPage=yes
DisableWelcomePage=no
DisableDirPage=auto
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0
OutputDir={#OutputDir}
OutputBaseFilename=FretLogic-Setup-{#AppVersion}
SetupIconFile=..\resources\fretlogic.ico
UninstallDisplayIcon={app}\{#AppExe}
UninstallDisplayName={#AppName}
Compression=lzma2/ultra64
SolidCompression=yes
LZMAUseSeparateProcess=yes
ChangesAssociations=yes
CloseApplications=yes
ShowLanguageDialog=auto
; Look: the app's dark graphite with its amber brand colour.
WizardStyle=modern dark hidebevels includetitlebar
WizardBackColor=#1b1e23
WizardImageBackColor=#15171b
WizardSmallImageBackColor=#1b1e23
WizardImageFile={#Art}\wizard-202.png,{#Art}\wizard-269.png,{#Art}\wizard-336.png,{#Art}\wizard-403.png,{#Art}\wizard-430.png,{#Art}\wizard-534.png
WizardSmallImageFile={#Art}\small-58.png,{#Art}\small-77.png,{#Art}\small-97.png,{#Art}\small-116.png,{#Art}\small-124.png,{#Art}\small-159.png

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"
Name: "norwegian"; MessagesFile: "compiler:Languages\Norwegian.isl"

[Messages]
english.WelcomeLabel1=Welcome to FretLogic
english.WelcomeLabel2=FretLogic turns guitar recordings into tablature you can play, edit, hear and print.%n%nThis installs version {#AppVersion} with everything included: the note models, the sampled guitar sounds and all licences. No administrator rights are needed.
english.FinishedHeadingLabel=FretLogic is ready
norwegian.WelcomeLabel1=Velkommen til FretLogic
norwegian.WelcomeLabel2=FretLogic gjør gitaropptak om til tabulatur du kan spille, redigere, høre og skrive ut.%n%nDette installerer versjon {#AppVersion} med alt inkludert: notemodellene, de samplede gitarlydene og alle lisenser. Du trenger ikke administratorrettigheter.
norwegian.FinishedHeadingLabel=FretLogic er klar

[CustomMessages]
english.AssocGroup=File types:
english.AssocProject=Open .fretlogic projects with FretLogic
english.ProjectType=FretLogic project
english.AudioOpenWith=Open audio file in FretLogic
norwegian.AssocGroup=Filtyper:
norwegian.AssocProject=Åpne .fretlogic-prosjekter med FretLogic
norwegian.ProjectType=FretLogic-prosjekt
norwegian.AudioOpenWith=Åpne lydfil i FretLogic

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked
Name: "assoc"; Description: "{cm:AssocProject}"; GroupDescription: "{cm:AssocGroup}"

[InstallDelete]
; Qt plugin folders from an older version: replaced as a whole, so no stale plugin lingers.
Type: filesandordirs; Name: "{app}\platforms"
Type: filesandordirs; Name: "{app}\styles"
Type: filesandordirs; Name: "{app}\imageformats"
Type: filesandordirs; Name: "{app}\iconengines"
Type: filesandordirs; Name: "{app}\generic"
Type: filesandordirs; Name: "{app}\tls"
Type: filesandordirs; Name: "{app}\networkinformation"

[Files]
Source: "{#SourceDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
; The same AppUserModelID as FretLogic.exe sets, so a pinned taskbar icon groups with the window.
Name: "{autoprograms}\{#AppName}"; Filename: "{app}\{#AppExe}"; AppUserModelID: "FretLogic.Studio"; Comment: "Guitar transcription and tab studio"
Name: "{autodesktop}\{#AppName}"; Filename: "{app}\{#AppExe}"; AppUserModelID: "FretLogic.Studio"; Tasks: desktopicon

[Registry]
; .fretlogic projects (HKA: per user, or machine-wide for an all-users install).
Root: HKA; Subkey: "Software\Classes\.fretlogic"; ValueType: string; ValueName: ""; ValueData: "FretLogic.Project"; Flags: uninsdeletevalue; Tasks: assoc
Root: HKA; Subkey: "Software\Classes\.fretlogic\OpenWithProgids"; ValueType: string; ValueName: "FretLogic.Project"; ValueData: ""; Flags: uninsdeletevalue; Tasks: assoc
Root: HKA; Subkey: "Software\Classes\FretLogic.Project"; ValueType: string; ValueName: ""; ValueData: "{cm:ProjectType}"; Flags: uninsdeletekey; Tasks: assoc
Root: HKA; Subkey: "Software\Classes\FretLogic.Project\DefaultIcon"; ValueType: string; ValueName: ""; ValueData: "{app}\{#AppExe},0"; Tasks: assoc
Root: HKA; Subkey: "Software\Classes\FretLogic.Project\shell\open\command"; ValueType: string; ValueName: ""; ValueData: """{app}\{#AppExe}"" ""%1"""; Tasks: assoc
; "Open with" for the audio formats FretLogic imports (never takes over the default player).
Root: HKA; Subkey: "Software\Classes\FretLogic.Audio"; ValueType: string; ValueName: ""; ValueData: "{cm:AudioOpenWith}"; Flags: uninsdeletekey
Root: HKA; Subkey: "Software\Classes\FretLogic.Audio\DefaultIcon"; ValueType: string; ValueName: ""; ValueData: "{app}\{#AppExe},0"
Root: HKA; Subkey: "Software\Classes\FretLogic.Audio\shell\open\command"; ValueType: string; ValueName: ""; ValueData: """{app}\{#AppExe}"" ""%1"""
Root: HKA; Subkey: "Software\Classes\.wav\OpenWithProgids"; ValueType: string; ValueName: "FretLogic.Audio"; ValueData: ""; Flags: uninsdeletevalue
Root: HKA; Subkey: "Software\Classes\.flac\OpenWithProgids"; ValueType: string; ValueName: "FretLogic.Audio"; ValueData: ""; Flags: uninsdeletevalue
Root: HKA; Subkey: "Software\Classes\.mp3\OpenWithProgids"; ValueType: string; ValueName: "FretLogic.Audio"; ValueData: ""; Flags: uninsdeletevalue
Root: HKA; Subkey: "Software\Classes\Applications\{#AppExe}\SupportedTypes"; ValueType: string; ValueName: ".fretlogic"; ValueData: ""; Flags: uninsdeletekey
Root: HKA; Subkey: "Software\Classes\Applications\{#AppExe}\SupportedTypes"; ValueType: string; ValueName: ".wav"; ValueData: ""
Root: HKA; Subkey: "Software\Classes\Applications\{#AppExe}\SupportedTypes"; ValueType: string; ValueName: ".flac"; ValueData: ""
Root: HKA; Subkey: "Software\Classes\Applications\{#AppExe}\SupportedTypes"; ValueType: string; ValueName: ".mp3"; ValueData: ""

[Run]
Filename: "{app}\{#AppExe}"; Description: "{cm:LaunchProgram,{#AppName}}"; Flags: nowait postinstall skipifsilent
