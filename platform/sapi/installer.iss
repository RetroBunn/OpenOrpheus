; OpenOrpheus's SAPI 5 voices: the installer, for Inno Setup 7 (docs/sapi.md).
;
;   "C:\Program Files\Inno Setup 7\ISCC.exe" platform\sapi\installer.iss
;
; after both release builds (cmake --build --preset x86-release and
; x64-release). It writes build\sapi\OpenOrpheus-SAPI5-Setup.exe.
;
; Everything it installs and registers has a name of OpenOrpheus's own, never
; Meridian One's, so that its Orpheus can be installed beside it: the folder
; (Program Files\OpenOrpheus), the files, the COM classes, the voices' tokens
; (OpenOrpheus_<uid>) and this installer's id.
;
; The folder holds the 32-bit engine, its configuration program, its exceptions
; editor, the voices and the 32-bit SAPI server; x64 below it holds the 64-bit
; engine and SAPI server, which read the same voices (OpenOrpheus.dll looks for
; them in the folder above when its own has none). Each server, registered by
; the regsvr32 of its own width, writes its class and one token per voice in
; its own view of the registry, so that 32-bit and 64-bit programs both have
; the voices.
;
; The page after the folder's has a box for each language, as OpenTV's installer
; has (by Aksel Cristoffersen): a language's voices are registered together.
; Every language's files are installed whichever are chosen. The engine drops
; from the user's saved voices those of a language its folder has not, and the
; NVDA add-on shares them, so leaving files out could lose voices the user
; changed. The choice is the registry's: the codes, "00001 00091", in Languages
; under HKLM\SOFTWARE\OpenOrpheus, in the 64-bit view, where both servers read
; it as they register (chosen_languages in register.cpp). Running the installer
; again shows the last choice, and another takes its place.

#ifndef BuildDir
  #define BuildDir AddBackslash(SourcePath) + "..\..\build"
#endif
#define X86 BuildDir + "\x86\Release"
#define X64 BuildDir + "\x64\Release"

; The languages, as the voices' names give them, in the page's order. Each is a
; component named for it and its code, hindi_00091, for /COMPONENTS= too.
#define LanguageCount 0
#dim LanguageCode[64]
#dim LanguageName[64]
#define AddLanguage(str C, str N) LanguageCode[LanguageCount] = C, LanguageName[LanguageCount] = N, LanguageCount = LanguageCount + 1
#expr AddLanguage("00055", "Brazilian Portuguese")
#expr AddLanguage("10086", "Cantonese")
#expr AddLanguage("00086", "Chinese Putonghua")
#expr AddLanguage("00038", "Croatian")
#expr AddLanguage("00042", "Czech")
#expr AddLanguage("00045", "Danish")
#expr AddLanguage("00031", "Dutch")
#expr AddLanguage("00358", "Finnish")
#expr AddLanguage("00033", "French")
#expr AddLanguage("00049", "German")
#expr AddLanguage("00030", "Greek")
#expr AddLanguage("00091", "Hindi")
#expr AddLanguage("00036", "Hungarian")
#expr AddLanguage("00039", "Italian")
#expr AddLanguage("00052", "Latin American Spanish")
#expr AddLanguage("00370", "Lithuanian")
#expr AddLanguage("00060", "Malay")
#expr AddLanguage("00047", "Norwegian")
#expr AddLanguage("00048", "Polish")
#expr AddLanguage("00351", "Portuguese")
#expr AddLanguage("00040", "Romanian")
#expr AddLanguage("00034", "Spanish")
#expr AddLanguage("00046", "Swedish")
#expr AddLanguage("00044", "UK English")
#expr AddLanguage("00001", "US English")
#expr AddLanguage("10044", "Welsh")

; Each has its folder in the build, and no folder is without its line here.
#define I 0
#sub CheckLanguage
  #if !DirExists(X86 + "\Language\" + LanguageCode[I])
    #error The build has no folder for a language of the installer's list
  #endif
#endsub
#for {I = 0; I < LanguageCount; I++} CheckLanguage
#define Folders 0
#define FindHandle
#define FindResult
#sub CountFolder
  #if Copy(FindGetFileName(FindHandle), 1, 1) != "."
    #expr Folders = Folders + 1
  #endif
#endsub
#for {FindHandle = FindResult = FindFirst(X86 + "\Language\*", faDirectory); FindResult; FindResult = FindNext(FindHandle)} CountFolder
#expr FindClose(FindHandle)
#if Folders != LanguageCount
  #error The build has a language that the installer's list has not
#endif

[Setup]
AppId={{4B17A0DD-2031-47DB-A344-C9DC902FE075}
AppName=OpenOrpheus
AppVersion=1.00
AppVerName=OpenOrpheus 1.00
AppPublisher=RetroBunn
DefaultDirName={autopf}\OpenOrpheus
DisableProgramGroupPage=yes
ArchitecturesAllowed=x86compatible or x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=admin
OutputDir={#BuildDir}\sapi
OutputBaseFilename=OpenOrpheus-SAPI5-Setup
Compression=lzma2/max
SolidCompression=yes
UninstallDisplayName=OpenOrpheus (SAPI 5 voices)
UninstallDisplayIcon={app}\OpenOConfig.exe
VersionInfoVersion=1.0.0.0
VersionInfoCompany=RetroBunn
VersionInfoDescription=OpenOrpheus SAPI 5 voices setup
; the files are the same whichever languages are chosen
ShowComponentSizes=no
AlwaysShowComponentsList=yes

[Messages]
WizardSelectComponents=Select Languages
SelectComponentsDesc=Which languages' voices should be installed?
SelectComponentsLabel2=Check the languages you want, and clear those you do not. Each has all of its voices. Click Next when you are ready to continue.
ReadyMemoComponents=Selected languages:

[Types]
Name: "all"; Description: "All languages"
Name: "none"; Description: "None, to check only the ones you want"
Name: "chosen"; Description: "The languages checked"; Flags: iscustom

[Components]
; the voices of a language cleared are taken out, so Setup need not warn that they stay
#sub LanguageComponent
Name: "{#StringChange(Lowercase(LanguageName[I]), " ", "_")}_{#LanguageCode[I]}"; Description: "{#LanguageName[I]}"; Types: all; Flags: disablenouninstallwarning
#endsub
#for {I = 0; I < LanguageCount; I++} LanguageComponent

[Files]
; The 32-bit engine, the voices and the programs, in the folder
Source: "{#X86}\OpenOrpheus.dll"; DestDir: "{app}"; Flags: ignoreversion restartreplace uninsrestartdelete
Source: "{#X86}\OpenOConfig.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#X86}\OpenOExn.dll"; DestDir: "{app}"; Flags: ignoreversion restartreplace uninsrestartdelete
Source: "{#X86}\Language\*"; DestDir: "{app}\Language"; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#X86}\NOTICE"; DestDir: "{app}"; Flags: ignoreversion
Source: "NOTICE"; DestDir: "{app}"; DestName: "NOTICE-SAPI.txt"; Flags: ignoreversion
Source: "..\..\LICENSE"; DestDir: "{app}"; DestName: "LICENSE.txt"; Flags: ignoreversion
Source: "..\..\NOTICE"; DestDir: "{app}"; DestName: "NOTICE-OpenOrpheus.txt"; Flags: ignoreversion
; The SAPI servers, registered after every file is in place
Source: "{#X86}\OpenOrpheusSAPI5.dll"; DestDir: "{app}"; Flags: ignoreversion regserver 32bit restartreplace uninsrestartdelete
Source: "{#X64}\OpenOrpheus.dll"; DestDir: "{app}\x64"; Check: Is64BitInstallMode; Flags: ignoreversion restartreplace uninsrestartdelete
Source: "{#X64}\OpenOrpheusSAPI5.dll"; DestDir: "{app}\x64"; Check: Is64BitInstallMode; Flags: ignoreversion regserver 64bit restartreplace uninsrestartdelete

[Registry]
; before the servers are registered, which read it
Root: HKLM; Subkey: "SOFTWARE\OpenOrpheus"; ValueType: string; ValueName: "Languages"; ValueData: "{code:ChosenLanguages}"; Flags: uninsdeletevalue uninsdeletekeyifempty

[Icons]
Name: "{autoprograms}\OpenOrpheus settings"; Filename: "{app}\OpenOConfig.exe"; WorkingDir: "{app}"

[UninstallDelete]
; the prompts' files the engine makes beside itself
Type: files; Name: "{app}\orp*.ini"

[Code]
{ The codes of the languages checked, "00001 00091": the end of each one's name. }
function ChosenLanguages(Param: String): String;
var
  Names: TStringList;
  I: Integer;
begin
  Result := '';
  Names := TStringList.Create;
  try
    Names.CommaText := WizardSelectedComponents(False);
    for I := 0 to Names.Count - 1 do begin
      if Result <> '' then
        Result := Result + ' ';
      Result := Result + Copy(Names[I], Length(Names[I]) - 4, 5);
    end;
  finally
    Names.Free;
  end;
end;

{ With nothing checked there would be no voices, so the page is not left. }
function NextButtonClick(CurPageID: Integer): Boolean;
begin
  Result := True;
  if (CurPageID = wpSelectComponents) and (WizardSelectedComponents(False) = '') then begin
    SuppressibleMsgBox('Choose at least one language.', mbError, MB_OK, IDOK);
    Result := False;
  end;
end;
