; ========================================================================
; Rift Installer - Auto-updating installer
; Consulta GitHub releases/latest y, si hay un .zip nuevo, lo descarga,
; extrae y sobrescribe los archivos en la carpeta de instalacion.
; Compila con: "C:\Program Files (x86)\Inno Setup 7\ISCC.exe" Rift.iss
; ========================================================================

#define MyAppName "Rift"
#define MyAppInstallerName "Rift Installer"
#define MyAppPublisher "ante290498194"
#define MyAppURL "https://github.com/ante290498194/Rift"
#define MyAppExecutable "RiftLauncher.exe"

[Setup]
AppId={{A1B2C3D4-E5F6-7890-ABCD-1234567890EF}}
AppName={#MyAppName}
AppVerName={#MyAppName}
AppPublisher={#MyAppPublisher}
AppPublisherURL={#MyAppURL}
AppSupportURL={#MyAppURL}
AppUpdatesURL={#MyAppURL}
DefaultDirName={pf}\{#MyAppName}
DefaultGroupName={#MyAppName}
AllowNoIcons=yes
LicenseFile=
OutputDir=installer
OutputBaseFilename=Rift Installer
SetupIconFile=RiftV2.ico
Compression=lzma
SolidCompression=yes
PrivilegesRequired=admin

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked

[Files]
Source: "build\Release\RiftLauncher.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "build\Release\RiftV2.ico"; DestDir: "{app}"; Flags: ignoreversion
Source: "build\Release\RiftV2.png"; DestDir: "{app}"; Flags: ignoreversion
Source: "build\Release\Sacramento-Regular.ttf"; DestDir: "{app}"; Flags: ignoreversion
Source: "build\Release\fa-solid-900.ttf"; DestDir: "{app}"; Flags: ignoreversion
Source: "build\Release\fa-brands-400.ttf"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{group}\{#MyAppName}"; Filename: "{app}\{#MyAppExecutable}"
Name: "{group}\{cm:UninstallProgram,{#MyAppName}}"; Filename: "{uninstallexe}"
Name: "{autodesktop}\{#MyAppName}"; Filename: "{app}\{#MyAppExecutable}"; Tasks: desktopicon

[Run]
Filename: "{app}\{#MyAppExecutable}"; Description: "{cm:LaunchProgram,{#StringChange(MyAppName, '&', '&&')}}"; Flags: nowait postinstall skipifsilent

[Code]

var
  gUpdateAvailable: Boolean;
  gNewVersion: String;
  gNewUrl: String;
  gUpdateZipPath: String;

function ShellExecuteA(hwnd: Longint; lpOperation: String; lpFile: String; lpParameters: String; lpDirectory: String; nShowCmd: Integer): Longint;
external 'ShellExecuteA@shell32.dll stdcall';

function DownloadFile(const Url, DestFile: String): Boolean;
var
  ResultCode: Integer;
  PsCmd: String;
begin
  Result := False;
  PsCmd := '-NoProfile -ExecutionPolicy Bypass -Command "Invoke-WebRequest -Uri ''' + Url + ''' -OutFile ''' + DestFile + '''"';
  if Exec('powershell.exe', PsCmd, '', SW_HIDE, ewWaitUntilTerminated, ResultCode) then
    Result := (ResultCode = 0);
end;

function RunPowerShellCmd(const Cmd: String; var ResultCode: Integer): Boolean;
var
  PsCmd: String;
begin
  Result := False;
  PsCmd := '-NoProfile -ExecutionPolicy Bypass -Command "' + Cmd + '"';
  Result := Exec('powershell.exe', PsCmd, '', SW_HIDE, ewWaitUntilTerminated, ResultCode);
end;

function HttpGet(const Url: String; var Response: String): Boolean;
var
  Http: Variant;
begin
  Result := False;
  Response := '';
  try
    Http := CreateOleObject('WinHttp.WinHttpRequest.5.1');
    Http.Open('GET', Url, False);
    Http.SetRequestHeader('User-Agent', 'RiftSetup/1.0');
    Http.Send();
    Response := Http.ResponseText;
    Result := True;
  except
  end;
end;

function FindTagName(const Json: String): String;
var
  S: String;
  P1, P2: Integer;
begin
  Result := '';
  S := Json;
  P1 := Pos('"tag_name"', S);
  if P1 > 0 then begin
    Delete(S, 1, P1 + Length('"tag_name"') - 1);
    P1 := Pos('"', S);
    if P1 > 0 then begin
      Delete(S, 1, P1);
      P2 := Pos('"', S);
      if P2 > 0 then
        Result := Copy(S, 1, P2 - 1);
    end;
  end;
end;

function FindZipUrl(const Json: String): String;
var
  S: String;
  P1, P2, P3: Integer;
  Candidate: String;
begin
  Result := '';
  S := Json;
  while True do begin
    P1 := Pos('"browser_download_url"', S);
    if P1 = 0 then Break;
    Delete(S, 1, P1 + Length('"browser_download_url"') - 1);
    P2 := Pos('"', S);
    if P2 = 0 then Break;
    Delete(S, 1, P2);
    P3 := Pos('"', S);
    if P3 = 0 then Break;
    Candidate := Copy(S, 1, P3 - 1);
    if (Length(Candidate) >= 4) then begin
      if Copy(Candidate, Length(Candidate) - 3, 4) = '.zip' then begin
        Result := Candidate;
        Exit;
      end;
    end;
    Delete(S, 1, P3);
  end;
end;

procedure CheckGitHubUpdate;
var
  Json: String;
  Tag: String;
  Url: String;
begin
  gUpdateAvailable := False;
  gNewVersion := '';
  gNewUrl := '';

  if not HttpGet('https://api.github.com/repos/ante290498194/Rift/releases/latest', Json) then
    Exit;

  Tag := FindTagName(Json);
  if Tag = '' then Exit;

  Url := FindZipUrl(Json);
  if Url = '' then Exit;

  gUpdateAvailable := True;
  gNewVersion := Tag;
  gNewUrl := Url;
end;

function InitializeSetup(): Boolean;
var
  TempDir: String;
  ZipPath: String;
begin
  Result := True;
  gUpdateAvailable := False;
  gNewVersion := '';
  gNewUrl := '';
  gUpdateZipPath := '';

  CheckGitHubUpdate();

  if gUpdateAvailable then begin
    TempDir := ExpandConstant('{tmp}');
    ZipPath := TempDir + '\Rift_Update.zip';
    gUpdateZipPath := ZipPath;

    MsgBox('A new version is available (' + gNewVersion + '). It will be downloaded and installed automatically.', mbInformation, MB_OK);

    if not DownloadFile(gNewUrl, ZipPath) then begin
      MsgBox('Could not download the update. The installer version will be installed.', mbInformation, MB_OK);
      gUpdateAvailable := False;
      Exit;
    end;
  end;
end;

function FindNewInstaller(const Folder: String; var FoundPath: String): Boolean;
var
  FindRec: TFindRec;
begin
  Result := False;
  FoundPath := '';
  if FindFirst(Folder + '\*', FindRec) then begin
    repeat
      if (FindRec.Name <> '.') and (FindRec.Name <> '..') then begin
        if (FindRec.Attributes and FILE_ATTRIBUTE_DIRECTORY) <> 0 then begin
          if FindNewInstaller(Folder + '\' + FindRec.Name, FoundPath) then begin
            Result := True;
            Exit;
          end;
        end else begin
          if (Length(FindRec.Name) >= 4) then begin
            if Copy(FindRec.Name, Length(FindRec.Name) - 3, 4) = '.exe' then begin
              if Pos('Rift Setup', FindRec.Name) > 0 then begin
                FoundPath := Folder + '\' + FindRec.Name;
                Result := True;
                Exit;
              end;
            end;
          end;
        end;
      end;
    until not FindNext(FindRec);
    FindClose(FindRec);
  end;
end;

procedure CurStepChanged(CurStep: TSetupStep);
var
  TempDir: String;
  ExtractDir: String;
  PsCmd: String;
  ResultCode: Integer;
  SrcFile: String;
  FindRec: TFindRec;
begin
  if CurStep = ssPostInstall then begin
    if gUpdateAvailable and (gUpdateZipPath <> '') then begin
      TempDir := ExpandConstant('{tmp}');
      ExtractDir := TempDir + '\Rift_Update';

      PsCmd := 'Expand-Archive -Path ''' + gUpdateZipPath + ''' -DestinationPath ''' + ExtractDir + ''' -Force';
      if not RunPowerShellCmd(PsCmd, ResultCode) or (ResultCode <> 0) then begin
        MsgBox('Could not extract the update. The installer version will be kept.', mbInformation, MB_OK);
        Exit;
      end;

      if FindFirst(ExtractDir + '\*', FindRec) then begin
        repeat
          if (FindRec.Name <> '.') and (FindRec.Name <> '..') then begin
            SrcFile := ExtractDir + '\' + FindRec.Name;
            if not CopyFile(SrcFile, ExpandConstant('{app}') + '\' + FindRec.Name, False) then begin
            end;
          end;
        until not FindNext(FindRec);
        FindClose(FindRec);
      end;

      MsgBox('Update complete.', mbInformation, MB_OK);
    end;
  end;
end;
