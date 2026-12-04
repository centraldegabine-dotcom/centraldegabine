; Central de Cabine - instalador em janelas (Inno Setup 6), sem janela de cmd nenhuma.
; Instala o app em %LOCALAPPDATA%\Programs\CentralATS (sem pedir administrador), mostra os jogos achados
; (ATS / ETS2) para escolher e instala neles os plugins, o .ini das telas e o mod da tela da cabine.
; Quem acha e instala nos jogos é o próprio CentralATS.exe (--listar-jogos / --instalar-jogo), a mesma
; lógica de Ajustes > Instalação; a desinstalação tira os plugins e o mod (--remover-jogos).
; O mapa que o jogador gerou (ui\mapa) e os logins (%LOCALAPPDATA%\CentralATS) ficam.
; Uso: ISCC.exe /DVersao=0.7.3-beta /DVersaoNum=0.7.3.0 /DDist=<pasta dist> /DSaida=<pasta> CentralATS.iss

#ifndef Versao
  #define Versao "beta"
#endif
#ifndef VersaoNum
  #define VersaoNum "0.0.0.0"
#endif
#ifndef Dist
  #define Dist "..\..\dist"
#endif
#ifndef Saida
  #define Saida "..\..\release"
#endif

[Setup]
AppId={{6D3B1F0A-7C1E-4E55-9C2B-8A3F2C1D9E47}
AppName=Central de Cabine
AppVersion={#Versao}
AppVerName=Central de Cabine {#Versao}
AppPublisher=Central de Cabine
AppPublisherURL=https://github.com/centraldegabine-dotcom/centraldegabine
AppSupportURL=https://github.com/centraldegabine-dotcom/centraldegabine/issues
AppUpdatesURL=https://github.com/centraldegabine-dotcom/centraldegabine/releases
VersionInfoVersion={#VersaoNum}
VersionInfoProductName=Central de Cabine
VersionInfoDescription=Instalador da Central de Cabine
; o plugin do jogo procura o app aqui (%LOCALAPPDATA%\Programs\CentralATS\CentralATS.exe)
DefaultDirName={localappdata}\Programs\CentralATS
DisableDirPage=yes
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0
OutputDir={#Saida}
OutputBaseFilename=CentralATS-Setup
SetupIconFile=..\app\central_ats.ico
UninstallDisplayIcon={app}\CentralATS.exe
UninstallDisplayName=Central de Cabine
WizardStyle=modern
WizardImageFile=assistente_grande_1.bmp,assistente_grande_2.bmp
WizardSmallImageFile=assistente_pequeno_55.bmp,assistente_pequeno_64.bmp,assistente_pequeno_83.bmp,assistente_pequeno_110.bmp
Compression=lzma2/max
SolidCompression=yes
; a Central aberta é fechada sozinha (com aviso) para trocar os arquivos
CloseApplications=yes
RestartApplications=no
ShowLanguageDialog=auto
UsedUserAreasWarning=no

[Languages]
Name: "brazilianportuguese"; MessagesFile: "compiler:Languages\BrazilianPortuguese.isl"
Name: "english"; MessagesFile: "compiler:Default.isl"

[Messages]
brazilianportuguese.WelcomeLabel2=Isto vai instalar a Central de Cabine {#Versao} no seu computador.%n%nA Central aparece na tela do painel dentro da cabine do American Truck Simulator e do Euro Truck Simulator 2: mapa com rota e voz, Spotify, YouTube, rádios e os apps do seu celular.%n%nFeche o jogo antes de continuar.
english.WelcomeLabel2=This will install Central de Cabine {#Versao} on your computer.%n%nCentral de Cabine shows up on the dashboard screen inside the cab in American Truck Simulator and Euro Truck Simulator 2: route map with voice, Spotify, YouTube, radios and your phone's apps.%n%nClose the game before continuing.
brazilianportuguese.FinishedLabel=A Central de Cabine foi instalada.%n%nNo jogo: abra o Gerenciador de Mods e ative "Central de Cabine - tela da cabine". Na primeira vez o jogo avisa sobre recursos avançados do SDK: clique em OK.%n%nCtrl+1 mostra ou esconde a Central por cima do jogo. Depois de atualizar o jogo, use Ajustes > Instalação na Central.
english.FinishedLabel=Central de Cabine has been installed.%n%nIn the game: open the Mod Manager and enable "Central de Cabine - tela da cabine". The first time, the game warns about advanced SDK features: click OK.%n%nCtrl+1 shows or hides Central de Cabine on top of the game. After a game update, use Settings > Installation in Central de Cabine.

[CustomMessages]
brazilianportuguese.JogosTitulo=Jogos
brazilianportuguese.JogosDescricao=Em quais jogos instalar a tela da Central?
brazilianportuguese.JogosTexto=A Central achou estes jogos. Neles vão o plugin (pasta bin\win_x64\plugins) e o mod da tela da cabine (Documentos).
brazilianportuguese.JogosNenhum=Nenhum jogo foi achado nas bibliotecas da Steam. Instale a Central assim mesmo e, depois de abrir o jogo uma vez, use Ajustes > Instalação.
brazilianportuguese.JogoAberto=(aberto)
brazilianportuguese.FecheOJogo=Feche o %1 antes de continuar: com o jogo aberto, os arquivos dele não podem ser trocados.
brazilianportuguese.InstalandoNoJogo=Instalando no %1...
brazilianportuguese.ErrosJogos=A Central foi instalada, mas não deu para instalar em algum jogo:%n%n%1%nDepois de resolver, use Ajustes > Instalação na Central.
english.JogosTitulo=Games
english.JogosDescricao=Which games should get the Central de Cabine cab screen?
english.JogosTexto=Central de Cabine found these games. They get the plugin (bin\win_x64\plugins folder) and the cab screen mod (Documents).
english.JogosNenhum=No game was found in your Steam libraries. Install Central de Cabine anyway and, after opening the game once, use Settings > Installation.
english.JogoAberto=(running)
english.FecheOJogo=Close %1 before continuing: while the game is running, its files can't be replaced.
english.InstalandoNoJogo=Installing into %1...
english.ErrosJogos=Central de Cabine was installed, but it couldn't be installed into a game:%n%n%1%nOnce that's sorted out, use Settings > Installation in Central de Cabine.
brazilianportuguese.WebView2Baixando=Baixando o Microsoft Edge WebView2 Runtime (a Central precisa dele para abrir)...
brazilianportuguese.WebView2Instalando=Instalando o Microsoft Edge WebView2 Runtime...
brazilianportuguese.WebView2Falhou=Não deu para instalar o Microsoft Edge WebView2 Runtime (%1).%n%nA Central vai ser instalada assim mesmo. Antes de abrir, instale o WebView2 pelo site da Microsoft:%n%nhttps://go.microsoft.com/fwlink/p/?LinkId=2124703
english.WebView2Baixando=Downloading Microsoft Edge WebView2 Runtime (Central de Cabine needs it to open)...
english.WebView2Instalando=Installing Microsoft Edge WebView2 Runtime...
english.WebView2Falhou=Microsoft Edge WebView2 Runtime couldn't be installed (%1).%n%nCentral de Cabine will be installed anyway. Before opening it, install WebView2 from Microsoft:%n%nhttps://go.microsoft.com/fwlink/p/?LinkId=2124703

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"

[Files]
Source: "{#Dist}\CentralATS.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#Dist}\LEIA-ME.txt"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#Dist}\ui\*"; DestDir: "{app}\ui"; Flags: ignoreversion recursesubdirs createallsubdirs
; o que vai dentro dos jogos fica guardado com o app (Ajustes > Instalação usa depois de o jogo atualizar)
Source: "{#Dist}\jogo\*"; DestDir: "{app}\jogo"; Flags: ignoreversion
Source: "{#Dist}\mapa\*"; DestDir: "{app}\mapa"; Flags: ignoreversion recursesubdirs createallsubdirs skipifsourcedoesntexist
Source: "{#Dist}\scrcpy\*"; DestDir: "{app}\scrcpy"; Flags: ignoreversion recursesubdirs createallsubdirs skipifsourcedoesntexist

[Icons]
Name: "{autoprograms}\Central de Cabine"; Filename: "{app}\CentralATS.exe"; Comment: "Central de Cabine - Ctrl+1 mostra/esconde por cima do jogo"
Name: "{autodesktop}\Central de Cabine"; Filename: "{app}\CentralATS.exe"; Comment: "Central de Cabine - Ctrl+1 mostra/esconde por cima do jogo"; Tasks: desktopicon

; nome antigo (Central ATS): a atualização troca os atalhos e não deixa os velhos para trás
[InstallDelete]
Type: files; Name: "{autoprograms}\Central ATS.lnk"
Type: files; Name: "{autodesktop}\Central ATS.lnk"

[Run]
Filename: "{app}\CentralATS.exe"; Description: "{cm:LaunchProgram,Central de Cabine}"; Flags: nowait postinstall skipifsilent

[UninstallRun]
Filename: "{app}\CentralATS.exe"; Parameters: "--remover-jogos"; Flags: runhidden waituntilterminated; RunOnceId: "RemoverJogos"

[UninstallDelete]
Type: filesandordirs; Name: "{app}\logs"

[Code]
const
  // Microsoft Edge WebView2 Runtime: a Central é feita nele. Quase todo Windows 11 já tem, mas Windows 10
  // novo ou Windows limpo (como a Área Restrita do Windows) não, e a Central nem abria. O instalador
  // confere e, se faltar, baixa o instalador oficial pequeno da Microsoft e roda sem janela.
  WebView2Guid = '{F3017226-FE2A-4295-8BDF-00C3A9A7E4C5}';
  WebView2Url = 'https://go.microsoft.com/fwlink/p/?LinkId=2124703';

var
  PaginaDownload: TDownloadWizardPage;
  PaginaJogos: TWizardPage;
  ListaJogos: TNewCheckListBox;
  TextoNenhum: TNewStaticText;
  Nomes, Pastas: TArrayOfString;
  Abertos: array of Boolean;
  ErrosJogos: String;

// o WebView2 está instalado? (para o computador todo ou só para este usuário)
function VersaoValida(Raiz: Integer; Chave: String): Boolean;
var
  V: String;
begin
  Result := RegQueryStringValue(Raiz, Chave, 'pv', V) and (V <> '') and (V <> '0.0.0.0');
end;

function WebView2Instalado: Boolean;
begin
  Result := VersaoValida(HKLM64, 'SOFTWARE\WOW6432Node\Microsoft\EdgeUpdate\Clients\' + WebView2Guid)
    or VersaoValida(HKLM32, 'SOFTWARE\Microsoft\EdgeUpdate\Clients\' + WebView2Guid)
    or VersaoValida(HKLM64, 'SOFTWARE\Microsoft\EdgeUpdate\Clients\' + WebView2Guid)
    or VersaoValida(HKCU, 'Software\Microsoft\EdgeUpdate\Clients\' + WebView2Guid);
end;

// baixa e instala o WebView2 (sem janela); se não der, avisa com o link e segue a instalação
procedure GarantirWebView2;
var
  Codigo: Integer;
  Arquivo: String;
begin
  if WebView2Instalado then
    exit;
  PaginaDownload.Clear;
  PaginaDownload.Add(WebView2Url, 'MicrosoftEdgeWebview2Setup.exe', '');
  PaginaDownload.SetText(CustomMessage('WebView2Baixando'), '');
  PaginaDownload.Show;
  try
    try
      PaginaDownload.Download;
      PaginaDownload.SetText(CustomMessage('WebView2Instalando'), '');
      PaginaDownload.ProgressBar.Style := npbstMarquee;
      Arquivo := ExpandConstant('{tmp}\MicrosoftEdgeWebview2Setup.exe');
      if not Exec(Arquivo, '/silent /install', '', SW_HIDE, ewWaitUntilTerminated, Codigo) then
        MsgBox(FmtMessage(CustomMessage('WebView2Falhou'), [SysErrorMessage(Codigo)]), mbError, MB_OK)
      else if not WebView2Instalado then
        MsgBox(FmtMessage(CustomMessage('WebView2Falhou'), ['código ' + IntToStr(Codigo)]), mbError, MB_OK);
    except
      MsgBox(FmtMessage(CustomMessage('WebView2Falhou'), [GetExceptionMessage]), mbError, MB_OK);
    end;
  finally
    PaginaDownload.ProgressBar.Style := npbstNormal;
    PaginaDownload.Hide;
  end;
end;

// pede para a Central (do pacote) a lista dos jogos: "nome|pasta|aberto" por linha
procedure LerJogos;
var
  Linhas: TStringList;
  Arquivo, L, Resto: String;
  I, P, N, Codigo: Integer;
begin
  SetArrayLength(Nomes, 0);
  SetArrayLength(Pastas, 0);
  SetArrayLength(Abertos, 0);
  Arquivo := ExpandConstant('{tmp}\jogos.txt');
  DeleteFile(Arquivo);
  if not Exec(ExpandConstant('{tmp}\CentralATS.exe'), '--listar-jogos "' + Arquivo + '"', '', SW_HIDE, ewWaitUntilTerminated, Codigo) then
    exit;
  if not FileExists(Arquivo) then
    exit;
  Linhas := TStringList.Create;
  try
    Linhas.LoadFromFile(Arquivo);
    for I := 0 to Linhas.Count - 1 do
    begin
      L := Trim(Linhas[I]);
      P := Pos('|', L);
      if P = 0 then
        continue;
      N := GetArrayLength(Nomes);
      SetArrayLength(Nomes, N + 1);
      SetArrayLength(Pastas, N + 1);
      SetArrayLength(Abertos, N + 1);
      Nomes[N] := Copy(L, 1, P - 1);
      Resto := Copy(L, P + 1, Length(L));
      P := Pos('|', Resto);
      if P > 0 then
      begin
        Pastas[N] := Copy(Resto, 1, P - 1);
        Abertos[N] := Copy(Resto, P + 1, 1) = '1';
      end else
      begin
        Pastas[N] := Resto;
        Abertos[N] := False;
      end;
    end;
  finally
    Linhas.Free;
  end;
end;

procedure MostrarJogos;
var
  I: Integer;
  Marcados: array of Boolean;
  Extra: String;
begin
  // guarda o que a pessoa já tinha desmarcado
  SetArrayLength(Marcados, ListaJogos.Items.Count);
  for I := 0 to ListaJogos.Items.Count - 1 do
    Marcados[I] := ListaJogos.Checked[I];
  ListaJogos.Items.Clear;
  for I := 0 to GetArrayLength(Nomes) - 1 do
  begin
    Extra := '';
    if Abertos[I] then
      Extra := ' ' + CustomMessage('JogoAberto');
    ListaJogos.AddCheckBox(Nomes[I] + Extra, Pastas[I], 0, True, True, False, False, nil);
    if I < GetArrayLength(Marcados) then
      ListaJogos.Checked[I] := Marcados[I];
  end;
  ListaJogos.Visible := GetArrayLength(Nomes) > 0;
  TextoNenhum.Visible := GetArrayLength(Nomes) = 0;
end;

procedure InitializeWizard;
var
  Texto: TNewStaticText;
begin
  ExtractTemporaryFile('CentralATS.exe');
  PaginaDownload := CreateDownloadPage(SetupMessage(msgWizardPreparing), SetupMessage(msgPreparingDesc), nil);
  PaginaJogos := CreateCustomPage(wpWelcome, CustomMessage('JogosTitulo'), CustomMessage('JogosDescricao'));
  Texto := TNewStaticText.Create(PaginaJogos);
  Texto.Parent := PaginaJogos.Surface;
  Texto.Caption := CustomMessage('JogosTexto');
  Texto.WordWrap := True;
  Texto.Width := PaginaJogos.SurfaceWidth;
  Texto.AutoSize := True;
  ListaJogos := TNewCheckListBox.Create(PaginaJogos);
  ListaJogos.Parent := PaginaJogos.Surface;
  ListaJogos.Top := Texto.Top + Texto.Height + ScaleY(12);
  ListaJogos.Width := PaginaJogos.SurfaceWidth;
  ListaJogos.Height := ScaleY(110);
  TextoNenhum := TNewStaticText.Create(PaginaJogos);
  TextoNenhum.Parent := PaginaJogos.Surface;
  TextoNenhum.Top := ListaJogos.Top;
  TextoNenhum.Width := PaginaJogos.SurfaceWidth;
  TextoNenhum.WordWrap := True;
  TextoNenhum.AutoSize := True;
  TextoNenhum.Caption := CustomMessage('JogosNenhum');
  LerJogos;
  MostrarJogos;
end;

// ao avançar da página dos jogos: o jogo marcado precisa estar fechado (as DLLs ficam em uso)
function NextButtonClick(CurPageID: Integer): Boolean;
var
  I: Integer;
begin
  Result := True;
  // "Instalar": antes de copiar, garante o WebView2 (sem ele a Central não abre)
  if CurPageID = wpReady then
  begin
    GarantirWebView2;
    exit;
  end;
  if CurPageID <> PaginaJogos.ID then
    exit;
  LerJogos;
  MostrarJogos;
  for I := 0 to GetArrayLength(Nomes) - 1 do
    if ListaJogos.Checked[I] and Abertos[I] then
    begin
      MsgBox(FmtMessage(CustomMessage('FecheOJogo'), [Nomes[I]]), mbInformation, MB_OK);
      Result := False;
      exit;
    end;
end;

// depois de copiar o app: a Central instala em cada jogo marcado (sem janela)
procedure CurStepChanged(CurStep: TSetupStep);
var
  I, Codigo: Integer;
  Resultado: String;
  Linhas: TStringList;
begin
  if CurStep <> ssPostInstall then
    exit;
  ErrosJogos := '';
  Resultado := ExpandConstant('{tmp}\resultado.txt');
  for I := 0 to GetArrayLength(Nomes) - 1 do
  begin
    if not ListaJogos.Checked[I] then
      continue;
    WizardForm.StatusLabel.Caption := FmtMessage(CustomMessage('InstalandoNoJogo'), [Nomes[I]]);
    DeleteFile(Resultado);
    if Exec(ExpandConstant('{app}\CentralATS.exe'), '--instalar-jogo "' + Pastas[I] + '" "' + Resultado + '"', '', SW_HIDE, ewWaitUntilTerminated, Codigo) and (Codigo = 0) then
      continue;
    Linhas := TStringList.Create;
    try
      if FileExists(Resultado) then
        Linhas.LoadFromFile(Resultado);
      ErrosJogos := ErrosJogos + '- ' + Nomes[I] + ': ' + Trim(Linhas.Text) + #13#10;
    finally
      Linhas.Free;
    end;
  end;
end;

procedure CurPageChanged(CurPageID: Integer);
begin
  if (CurPageID = wpFinished) and (ErrosJogos <> '') then
    WizardForm.FinishedLabel.Caption := FmtMessage(CustomMessage('ErrosJogos'), [ErrosJogos]);
end;
