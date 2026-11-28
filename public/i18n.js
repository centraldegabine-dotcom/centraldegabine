// Central de Cabine - interface em inglês (Ajustes > Tela e aparência > Idioma / Language).
// A interface é escrita em português; com "en", os textos da tela, placeholders e dicas são trocados
// pelo dicionário abaixo, inclusive os que aparecem depois (observador de mudanças). A voz da
// Central e as notificações continuam em português por enquanto.
"use strict";

const LANG = store.get("lang", "pt");

const EN = {
  "Mapa de mod": "Map mod", "Mapa de mod ligado": "Map mod on", "Mapa de mod desligado": "Map mod off",
  "ProMods, RBR…: usa o mapa do jogo e desliga as manobras e a busca da Central (as estradas do mod não estão no mapa dela)":
    "ProMods, RBR…: uses the game's map and turns off the Central's maneuvers and search (the mod's roads aren't in its map)",
  "Ir para: cidade, empresa ou posto": "Go to: city, company or fuel stop", "Cidade": "City",
  "empresa": "company", "Posto": "Fuel stop", "Posto mais próximo": "Nearest fuel stop",
  "Ir ao posto mais próximo": "Go to the nearest fuel stop", "Mapa da Central ainda não carregado": "Central map not loaded yet",
  "Moeda": "Currency", "Automática (pelo jogo)": "Automatic (from the game)", "R$ (real)": "R$ (real)",
  "$ (dólar)": "$ (dollar)", "€ (euro)": "€ (euro)", "£ (libra)": "£ (pound)",
  "Versão": "Version", "Verificar atualização": "Check for updates", "Verificando…": "Checking…",
  "Nova versão disponível": "New version available", "Baixar": "Download",
  "Você está na versão mais nova": "You're on the latest version",
  "Não consegui verificar agora": "Couldn't check for updates",
  "Confira a conexão e tente de novo.": "Check your connection and try again.",
  "Tela dividida": "Split screen", "Escolha o que fica em cada lado. Arraste a divisória para mudar o tamanho.": "Pick what goes on each side. Drag the divider to resize.",
  "Lado grande": "Main side", "Do lado, em cima": "Side, top", "Do lado, embaixo": "Side, bottom", "Largura": "Width", "Altura do lado": "Side height",
  "Trocar os lados": "Swap sides", "Pronto": "Done", "Nenhum": "None", "GPS": "GPS", "Música": "Music", "Consumo": "Fuel use", "Celular": "Phone",
  "Metade": "Half", "Mais em cima": "More on top", "Mais embaixo": "More on bottom", "Tanque": "Tank", "consumo médio": "average consumption",
  "gasto na entrega": "used this delivery", "de autonomia ·": "range ·",
  "Entrega concluída": "Delivery complete", "Diário de bordo": "Logbook", "Copiar": "Copy", "Fechar": "Close",
  "Modo demonstração": "Demo mode", "Voltar ao jogo": "Back to game", "Mapa do jogo: entre na cabine": "Game map: get in the cab",
  "tempo": "time", "chegada": "arrival", "descanso": "rest", "prazo": "deadline", "Procurando apps no celular…": "Looking for phone apps…",
  "Nada tocando": "Nothing playing", "Toque para abrir o Spotify": "Tap to open Spotify", "% comb.": "% fuel", "marcha": "gear",
  "piloto": "cruise", "Viagem": "Trip", "Avisos": "Alerts", "Paradas à frente": "Stops ahead", "Direção econômica": "Eco driving",
  "Dirija um pouco para ver a nota": "Drive a little to get a score", "Tela do celular desligada": "Phone screen off",
  "O Android Auto do celular só funciona no app Central de Cabine para Windows.": "Phone apps only work in the Central de Cabine Windows app.",
  "Conectar o celular": "Connect the phone", "No celular, ative a": "On the phone, turn on", "Depuração USB": "USB debugging",
  "No Xiaomi/POCO, ligue também": "On Xiaomi/POCO, also turn on", "Depuração USB (configurações de segurança)": "USB debugging (security settings)",
  "para os toques funcionarem.": "so taps work.", "Sem cabo:": "No cable:", "Conectar sem fio (QR code)": "Connect wirelessly (QR code)",
  "Ligue o cabo USB e aceite \"Permitir depuração USB\" no celular. A Central conecta sozinha.": "Plug in the USB cable and accept \"Allow USB debugging\" on the phone. The Central connects by itself.",
  "(Configurações → Sobre o telefone → toque 7× em \"Número da versão\" → Opções do desenvolvedor → Depuração USB).": "(Settings → About phone → tap \"Build number\" 7× → Developer options → USB debugging).",
  "Mapa": "Map", "Painel": "Dashboard", "Rádio": "Radio", "Telefone": "Phone", "Mensagens": "Messages", "Caminhão": "Truck", "Ajustes": "Settings",
  "Entre na cabine: o mapa do GPS do jogo aparece aqui": "Get in the cab: the game's GPS map shows here", "Depois": "Then",
  "Tocando": "Now playing", "Use a aba Playlists": "Use the Playlists tab", "Abrir o Spotify": "Open Spotify", "Suas playlists aqui": "Your playlists here",
  "Entre com a sua conta em Ajustes → Contas → Spotify para ver suas playlists, músicas curtidas e tocadas recentemente.": "Log in under Settings → Accounts → Spotify to see your playlists, liked songs and recently played.",
  "Salvar": "Save", "Toque numa playlist para tocar no player embutido.": "Tap a playlist to play it in the built-in player.",
  "Ampliar": "Enlarge", "Fixado": "Pinned", "Ampliar a central no meio do jogo": "Show the head unit large in the middle of the game",
  "Voltar": "Back", "Início": "Home", "Pesquisar": "Search", "Abrir": "Open", "Abrindo o YouTube…": "Opening YouTube…",
  "Escolha uma rádio": "Pick a station", "Rádios do Brasil, dos EUA e do jogo": "Stations from Brazil, the US and the game",
  "Som: Normal": "Sound: Normal", "Som: Mais grave": "Sound: More bass", "Som: Voz": "Sound: Voice", "Som: Estrada": "Sound: Highway",
  "Country EUA": "US Country", "Do estado": "This state", "Do jogo": "In-game", "Favoritas": "Favorites", "Recentes": "Recent", "Contatos": "Contacts",
  "Nenhuma ligação ainda": "No calls yet", "Despacho": "Dispatch", "Chamando…": "Calling…", "Notificações": "Notifications", "Limpar": "Clear",
  "Nenhuma notificação por enquanto": "No notifications yet", "hodômetro": "odometer", "Combustível": "Fuel", "Consumo médio": "Average consumption",
  "Óleo": "Oil", "Água": "Water", "Bateria": "Battery", "Ar dos freios": "Brake air", "Danos": "Damage", "Motor": "Engine", "Câmbio": "Transmission",
  "Cabine": "Cabin", "Chassi": "Chassis", "Rodas": "Wheels", "Manutenção": "Maintenance", "Entrega": "Delivery", "Computador de bordo": "Trip computer",
  "Sem entrega": "No delivery", "Agora": "Now", "Plano": "Plan", "Histórico": "History", "Recordes": "Records",
  "Combustível até o destino": "Fuel to destination", "Descanso": "Rest", "Carregando o mapa…": "Loading the map…", "Prazo da entrega": "Delivery deadline",
  "rodado nesta entrega": "driven this delivery", "dirigindo": "driving", "média": "average", "consumo": "consumption", "combustível gasto": "fuel used",
  "diesel até o destino": "diesel to destination", "autonomia": "range", "multas e pedágios": "fines and tolls", "nota econômica": "eco score", "dica": "tip",
  "Planejar": "Plan", "Aceite uma carga ou escolha um destino para montar o plano da viagem": "Take a job or pick a destination to build the trip plan",
  "O plano usa o consumo médio e o ritmo de agora, os postos e estacionamentos da rota e o preço do diesel de cada estado. Ele se refaz sozinho enquanto você dirige.": "The plan uses your current consumption and pace, the fuel stations and parking on the route and each state's diesel price. It updates as you drive.",
  "Conquistas": "Achievements", "Por caminhão": "By truck", "entregas": "deliveries", "rodados": "driven", "ganhos": "earned", "Ganhos": "Earnings",
  "Por dia": "Per day", "Por semana": "Per week", "As entregas terminadas aparecem aqui.": "Finished deliveries show up here.",
  "Acelerador": "Throttle", "Freio": "Brake", "Farol": "Lights", "Alto": "High", "Limp.": "Wipers", "Ar": "Air", "Reboque": "Trailer", "Carga": "Cargo",
  "Tela e aparência": "Display", "Navegação e alertas": "Navigation & alerts", "Som e voz": "Sound & voice", "Celular": "Phone", "Contas": "Accounts",
  "Na tela do jogo": "On the game screen", "Botões do volante": "Wheel buttons", "Segunda tela": "Second screen", "Sistema": "System", "Tema": "Theme",
  "Automático (dia/noite do jogo e farol)": "Automatic (game day/night and headlights)", "Sempre escuro": "Always dark", "Sempre claro": "Always light",
  "Cor de destaque": "Accent color", "Brilho automático na cabine (mais fraco à noite no jogo)": "Automatic cab brightness (dimmer at night in game)",
  "Brilho da tela da cabine": "Cab screen brightness", "Tamanho das letras na cabine": "Text size in the cab", "Pequeno": "Small", "Médio": "Medium", "Grande": "Large",
  "Unidades": "Units", "Automático (mi no ATS, km no ETS2)": "Automatic (mi in ATS, km in ETS2)", "Milhas e mph": "Miles and mph", "Quilômetros e km/h": "Kilometers and km/h",
  "Tela inicial: cartão de cima": "Home: top card", "Música": "Music", "Tela inicial: cartão de baixo": "Home: bottom card",
  "Celular na tela inicial (quando conectado)": "Phone on the home screen (when connected)", "Estilo do painel do motorista": "Driver dashboard style",
  "Moderno": "Modern", "Minimalista (só o essencial)": "Minimal (essentials only)", "Clássico (ponteiros com marcas)": "Classic (dials with marks)",
  "Tela ao abrir": "Screen on start", "A última usada": "The last one used", "Painel do motorista": "Driver dashboard",
  "Da Central (postos, plano de viagem, destino livre)": "Central (fuel stops, trip plan, free destination)", "Do próprio jogo (o GPS do caminhão)": "The game's own (truck GPS)",
  "O mapa da Central ainda não foi gerado neste PC: toque em Gerar mapa. Até lá, fica o mapa do jogo.": "The Central map hasn't been generated on this PC yet: tap Generate map. Until then, the game map is used.",
  "Mapa da Central": "Central map", "gera a partir do seu jogo (alguns minutos)": "built from your game (a few minutes)", "Gerar mapa": "Generate map",
  "Voz da navegação (curvas e distância)": "Navigation voice (turns and distance)", "Falar o limite de velocidade": "Say the speed limit",
  "Avisar acima do limite a partir de": "Warn above the limit from", "No limite": "At the limit", "Aproximar o mapa nos cruzamentos e saídas": "Zoom the map at junctions and exits",
  "Postos e estacionamentos no mapa": "Fuel stations and parking on the map", "Bip enquanto estiver acima do limite": "Beep while over the limit",
  "Velocidade e limite por cima dos outros apps": "Speed and limit on top of other apps", "Avisar se o combustível não der para chegar": "Warn if fuel won't last",
  "Avisar se precisar dormir antes de chegar": "Warn if I need to sleep before arriving", "Avisar se a entrega for atrasar": "Warn if the delivery will be late",
  "Avisar balança e pedágio à frente": "Warn about weigh stations and tolls ahead", "Avisar batida e dano na carga": "Warn about crashes and cargo damage",
  "Lembrar da oficina com desgaste alto": "Remind me of the service shop on high wear", "Ligação da transportadora ao pegar carga": "Dispatcher call when taking a job",
  "Volume da voz": "Voice volume", "Velocidade da voz": "Voice speed", "Devagar": "Slow", "Rápida": "Fast",
  "Volume da música pela velocidade (mais baixo parado, normal na estrada)": "Music volume follows speed (lower when stopped)",
  "Abaixar a música quando a voz falar": "Lower the music when the voice speaks", "Som ao tocar nos botões": "Button tap sound",
  "Comando de voz no botão do microfone": "Voice commands on the microphone button", "Testar a voz": "Test the voice", "Falar": "Speak",
  "Preço do diesel": "Diesel price", "($ por galão)": "($ per gallon)", "Lembrete de pausa para você (tempo real jogando)": "Break reminder for you (real play time)",
  "Desligado": "Off", "A cada 1 hora": "Every hour", "A cada 1h30": "Every 1h30", "A cada 2 horas": "Every 2 hours",
  "Exportar o histórico (planilha para o Excel)": "Export the history (Excel spreadsheet)", "Exportar": "Export", "Histórico de viagens": "Trip history",
  "Apagar histórico": "Clear history", "O resumo aparece ao terminar cada entrega: distância, tempo, consumo, quanto ganhou, multas e pedágios.": "The summary shows after each delivery: distance, time, consumption, earnings, fines and tolls.",
  "Mostrar mensagens e ligações do celular": "Show phone messages and calls", "Ler as mensagens em voz alta": "Read messages aloud", "Tela do celular": "Phone screen",
  "Mostra os apps do seu Android (Spotify, WhatsApp, Waze, ligações) ao lado do mapa do jogo, também na tela do GPS da cabine. Usa o scrcpy (código aberto), pelo cabo USB ou pelo Wi-Fi.": "Shows your Android apps (Spotify, WhatsApp, Waze, calls) next to the map, also on the cab GPS screen. Uses scrcpy (open source), over USB or Wi-Fi.",
  "Desconectar": "Disconnect", "Conectar": "Connect", "Conectar outro celular": "Connect another phone", "Quadros por segundo": "Frames per second",
  "Automático (30, mais leve)": "Automatic (30, lighter)", "Apagar a tela do celular enquanto usa": "Turn the phone screen off while in use",
  "Disponível no app Central de Cabine para Windows": "Available in the Central de Cabine Windows app",
  "Sua conta: playlists, músicas curtidas e tocadas recentemente": "Your account: playlists, liked and recently played songs",
  "Entrar com o Spotify": "Log in with Spotify", "Entrar de novo": "Log in again", "Sair": "Log out", "Não conectado": "Not connected",
  "Como pegar o Client ID (grátis, uns 2 minutos)": "How to get the Client ID (free, about 2 minutes)", "No navegador, abra": "In the browser, open",
  "e entre com a sua conta do Spotify.": "and log in with your Spotify account.", "Clique em": "Click", ". Nome:": ". Name:", ". Descrição: qualquer uma.": ". Description: anything.",
  "Em": "In", ", coloque exatamente:": ", enter exactly:", "e clique em Add.": "and click Add.", "Marque": "Check", ", aceite os termos e salve.": ", accept the terms and save.",
  "Abra o app criado, vá em": "Open the new app, go to", ", copie o": ", copy the", "e cole aqui. Depois clique em": "and paste it here. Then click",
  "O login é na página oficial do Spotify: a Central nunca vê a sua senha. Tocar uma playlist direto pela Central precisa do Premium; na conta grátis ela abre a playlist no Spotify da Central.": "You log in on Spotify's official page: the Central never sees your password. Playing a playlist directly needs Premium; free accounts open it in the Central's Spotify player.",
  "Seus podcasts": "Your podcasts", "Sua biblioteca": "Your library", "Tocadas recentemente": "Recently played", "Músicas Curtidas": "Liked Songs",
  "No navegador: cole links de vídeos": "In the browser: paste video links", "Entrar no Google": "Sign in to Google", "Entrar no YouTube": "Sign in to YouTube",
  "YouTube no carro": "YouTube in the truck", "Do celular, quando estiver conectado": "From the phone, when connected", "Do PC": "From the PC",
  "Abre o login do Google dentro da tela do YouTube. Depois disso ficam suas inscrições, playlists e o Premium (sem anúncios), se tiver.": "Opens the Google login inside YouTube. Then your subscriptions, playlists and Premium (no ads) are there.",
  "Tela do GPS deste caminhão": "This truck's GPS screen", "para caminhões de mod em que a Central sai fora do lugar": "for modded trucks where the Central is misplaced",
  "Orientação da tela": "Screen orientation", "corrige sozinho a Central de cabeça para baixo ou espelhada, em qualquer caminhão": "automatically fixes Central upside down or mirrored, on any truck", "Auto-corrigir": "Auto-fix",
  "Calibrar": "Calibrate", "O GPS do caminhão mostra uma grade colorida com números. Olhe a tela do painel e digite o número da casa que aparece": "The truck GPS shows a colored grid with numbers. Look at the dashboard screen and type the number of the cell that is",
  "inteira": "fully visible", "em cada canto:": "in each corner:", "Canto de cima, à esquerda": "Top-left corner", "Canto de baixo, à direita": "Bottom-right corner",
  "Os números aparecem": "The numbers look", "Normais": "Normal", "De cabeça para baixo": "Upside down", "Espelhados": "Mirrored",
  "De cabeça para baixo e espelhados": "Upside down and mirrored", "Cancelar": "Cancel",
  "Aparecem por cima da imagem do jogo, em qualquer câmera e em caminhão sem GPS.": "Shown on top of the game image, in any camera and in trucks without GPS.",
  "HUD no para-brisa (velocidade, limite, próxima curva, marcha)": "Windshield HUD (speed, limit, next turn, gear)", "Minimapa no canto": "Corner minimap",
  "Avisos e mensagens na tela": "Alerts and messages on screen", "Altura do HUD": "HUD height", "Tamanho": "Size", "Transparência do HUD": "HUD transparency",
  "Lado do minimapa": "Minimap side", "Esquerda (embaixo)": "Left (bottom)", "Direita (embaixo)": "Right (bottom)", "Direita (em cima)": "Right (top)",
  "Precisa do plugin da tela da cabine instalado. Se o jogo ficar mais lento, desligue o minimapa (é o que mais pesa).": "Needs the cab screen plugin. If the game slows down, turn off the minimap (it's the heaviest).",
  "Escolha um botão do volante ou do controle para cada função. Toque em \"Definir\" e aperte o botão. Use botões que o jogo não usa.": "Pick a wheel or controller button for each function. Tap \"Set\" and press the button. Use buttons the game doesn't use.",
  "Comando de voz": "Voice command", "nenhum": "none", "Definir": "Set", "Próxima música": "Next song", "Música anterior": "Previous song",
  "Pausar / tocar": "Pause / play", "Trocar de tela": "Switch screen", "Tela inicial": "Home screen", "Atender ligação": "Answer call",
  "Recusar / desligar ligação": "Decline / hang up", "Próxima rádio": "Next station", "Rádio anterior": "Previous station",
  "Ligar/desligar o HUD na tela do jogo": "Toggle the HUD on the game screen", "Abrir a Central num tablet ou celular pelo Wi-Fi": "Open the Central on a tablet or phone over Wi-Fi",
  "Com o tablet no": "With the tablet on the", "mesmo Wi-Fi": "same Wi-Fi", ", leia o QR com a câmera ou abra no navegador:": ", scan the QR with the camera or open in the browser:",
  "Se o Windows perguntar sobre o firewall, permita para \"Redes privadas\". A segunda tela mostra o mapa, a viagem e o painel; música e celular ficam no PC.": "If Windows asks about the firewall, allow \"Private networks\". The second screen shows the map, trip and dashboard; music and phone stay on the PC.",
  "Esta já é a segunda tela (ou o navegador do PC).": "This is already the second screen (or the PC browser).",
  "Na cabine: GPS de celular ou navegador portátil": "In the cab: phone GPS or portable navigator", "Mostrar outra tela da Central no acessório": "Show another Central screen on the accessory",
  "O acessório mostra": "The accessory shows", "Spotify (tocando agora)": "Spotify (now playing)", "Apps do celular": "Phone apps",
  "Compre o \"GPS de celular\" ou o \"navegador portátil\" nos acessórios do interior do caminhão. O GPS do painel continua com a Central de sempre; o acessório mostra só a tela escolhida aqui.": "Buy the \"phone GPS\" or \"portable navigator\" in the truck's interior accessories. The dashboard GPS keeps the usual Central; the accessory shows only the screen chosen here.",
  "Mostrar na tela do GPS da cabine": "Show on the cab GPS screen", "Atualização": "Refresh", "Rápida (4×/s)": "Fast (4×/s)", "Normal (2×/s)": "Normal (2×/s)",
  "Economia (1×/s)": "Saver (1×/s)", "Forçar modo demonstração": "Force demo mode", "Rastro do mapa": "Map trail", "Apagar rastro": "Clear trail",
  "Mostrar por cima do jogo": "Show on top of the game", "Tela cheia": "Full screen", "Entrar em tela cheia": "Enter full screen",
  "Relatório para suporte (quando algo der errado)": "Support report (when something goes wrong)", "Gerar relatório": "Create report",
  "Junta numa pasta da Área de Trabalho os relatórios da Central, do celular, da tela da cabine e do jogo. Senhas e logins não vão junto.": "Collects the Central, phone, cab screen and game logs into a Desktop folder. Passwords and logins are left out.",
  "Conectar o celular sem fio": "Connect the phone wirelessly", "Celular e PC no": "Phone and PC on the", "No celular: Configurações → Opções do desenvolvedor →": "On the phone: Settings → Developer options →",
  "Depuração por Wi-Fi": "Wireless debugging", "(ligue).": "(turn on).", "Toque em": "Tap", "Parear dispositivo com código QR": "Pair device with QR code",
  "e aponte para este QR.": "and point it at this QR.", "Esperando o celular ler o QR…": "Waiting for the phone to scan the QR…",
  "O QR fica em \"pareando\" e não termina? Use o código": "QR stuck on \"pairing\"? Use the code", "Na mesma tela do celular, toque em": "On the same phone screen, tap",
  "Parear dispositivo com código de pareamento": "Pair device with pairing code", "e copie aqui:": "and copy here:", "IP e porta do pareamento": "Pairing IP and port",
  "Código de 6 números": "6-digit code", "IP e porta da conexão": "Connection IP and port", "(no topo da tela \"Depuração por Wi-Fi\")": "(at the top of the \"Wireless debugging\" screen)",
  "Parear com código": "Pair with code", "Sinal": "Signal", "Conexão com o jogo": "Game connection", "Android Auto do celular": "Phone apps",
  "Falar o resumo da viagem": "Speak the trip summary", "Assistente de voz": "Voice assistant", "Todos os apps": "All apps", "Voltar ao jogo (Ctrl+1)": "Back to game (Ctrl+1)",
  "Minimapa": "Minimap", "Mapa do jogo": "Game map", "Aproximar": "Zoom in", "Afastar": "Zoom out", "App do celular": "Phone app", "Anterior": "Previous",
  "Tocar/pausar": "Play/pause", "Próxima": "Next", "Voltar no app": "Back in the app", "Pesquisar no YouTube": "Search YouTube", "Vídeo anterior": "Previous video",
  "Tocar ou pausar": "Play or pause", "Próximo vídeo": "Next video", "Girar com o caminhão": "Rotate with the truck", "Seguir caminhão": "Follow the truck",
  "Curtir": "Like", "Aleatório": "Shuffle", "Repetir": "Repeat", "Cole o link de uma playlist ou álbum do Spotify para salvar aqui": "Paste a Spotify playlist or album link to save it here",
  "Início do YouTube": "YouTube home", "Recarregar": "Reload", "Sair do vídeo": "Leave the video", "Cole o link de um vídeo, live ou playlist do YouTube": "Paste a YouTube video, live or playlist link",
  "Voltar 10 segundos": "Back 10 seconds", "Avançar 10 segundos": "Forward 10 seconds", "Legendas": "Captions", "Buscar rádio, gênero ou idioma": "Search station, genre or language",
  "Equalizador": "Equalizer", "Atender": "Answer", "Desligar": "Hang up", "Sem carga? Escolha o destino (cidade)": "No job? Pick a destination (city)",
  "Freio de mão": "Parking brake", "Freio motor": "Engine brake", "Seta": "Turn signal", "Farol baixo": "Low beam", "Farol alto": "High beam",
  "Pisca-alerta": "Hazards", "Limpador": "Wipers", "Bloqueio do diferencial": "Diff lock", "Reserva": "Low fuel", "Motor ligado": "Engine on",
  "Azul (padrão)": "Blue (default)", "Verde": "Green", "Vermelho": "Red", "Laranja": "Orange", "Roxo": "Purple", "Ciano": "Cyan", "Dourado": "Gold",
  "Mostrar a tela do celular": "Show the phone screen", "Client ID do Spotify (32 letras e números)": "Spotify Client ID (32 letters and numbers)",
  "Celular conectado": "Phone connected", "Conectando ao celular…": "Connecting to the phone…", "Conecte seu Android": "Connect your Android",
  "Aceite no celular": "Accept on the phone", "Celular desconectado": "Phone disconnected", "Conectado": "Connected", "Conectar o celular de novo": "Connect the phone again",
  "Qual tela": "Which screen", "Painel do caminhão": "Truck dashboard", "Suporte de celular (acessório)": "Phone holder (accessory)",
  "Navegador portátil (acessório)": "Portable navigator (accessory)",
  "Idioma / Language": "Language / Idioma", "Português": "Português", "Calibrando": "Calibrating", "Tela cheia sem bordas": "Borderless full screen",
  "Servidor de telemetria não encontrado. Abra o Ets2Telemetry.exe e o ATS.": "Telemetry server not found. Open Ets2Telemetry.exe and ATS.",
  "demonstração · Servidor de telemetria não encontrado. Abra o Ets2Telemetry.exe e o ATS.": "demo · Telemetry server not found. Open Ets2Telemetry.exe and ATS.",
  "Dá para chegar": "Enough to arrive", "Dá para chegar antes de dormir": "You can arrive before sleeping", "Vai precisar dormir antes de chegar": "You'll need to sleep before arriving",
  "até precisar dormir": "until you need to sleep",
  "No navegador o Spotify só toca prévias de 30 s, a não ser que você entre na sua conta em open.spotify.com. No app Central de Cabine ele toca dentro da própria Central.": "In the browser Spotify only plays 30 s previews unless you log in at open.spotify.com. In the Central de Cabine app it plays inside the Central itself.",
  "A central usa o app do Spotify do seu PC. Entre na sua conta nele (grátis ou Premium) e toque uma música: ela aparece aqui e você troca de faixa pela central. Também funciona com YouTube Music, Apple Music e Deezer.": "The Central uses your PC's Spotify app. Log in there (free or Premium) and play a song: it shows here and you can skip tracks from the Central. Also works with YouTube Music, Apple Music and Deezer.",
  "Toque no microfone e fale: \"quanto falta\", \"próximo posto\", \"onde posso dormir\", \"próxima música\", \"abrir o mapa\", \"combustível\", \"prazo\", \"minha nota\", \"resumo\"…": "Tap the microphone and speak (voice commands are in Portuguese for now): \"quanto falta\", \"próximo posto\", \"próxima música\", \"abrir o mapa\"…",
};
// dias da semana nos horários ("Seg 14:26")
const EN_DAYS = { Seg: "Mon", Ter: "Tue", Qua: "Wed", Qui: "Thu", Sex: "Fri", Sáb: "Sat", Dom: "Sun" };
// textos montados com números ou nomes no meio
const EN_PATTERNS = [
  [/^(Seg|Ter|Qua|Qui|Sex|Sáb|Dom)( .*)$/, (m) => EN_DAYS[m[1]] + m[2]],
  [/^chega (.*)$/, (m) => "arrives " + m[1]],
  [/^Siga para (.*)$/, (m) => "Head to " + m[1]],
  [/^Faltam (.*), autonomia (.*) · chega com (.*)$/, (m) => `${m[1]} to go, range ${m[2]} · arrives with ${m[3]}`],
  [/^Passo (\d+) de (\d+): (.*)$/, (m) => `Step ${m[1]} of ${m[2]}: ${m[3]}`],
];

function i18nTr(text) {
  const t = text.trim();
  if (!t) return text;
  let out = EN[t];
  if (!out) {
    for (const [re, fn] of EN_PATTERNS) {
      const m = re.exec(t);
      if (m) {
        out = fn(m);
        break;
      }
    }
    if (!out) return text;
  }
  return text.replace(t, out);
}

function translateTree(root) {
  const w = document.createTreeWalker(root, NodeFilter.SHOW_TEXT);
  while (w.nextNode()) {
    const n = w.currentNode;
    const p = n.parentElement;
    if (!p || p.tagName === "SCRIPT" || p.tagName === "STYLE") continue;
    const v = i18nTr(n.nodeValue);
    if (v !== n.nodeValue) n.nodeValue = v;
  }
  const els = root.querySelectorAll ? root.querySelectorAll("[placeholder],[title],[aria-label]") : [];
  for (const el of els)
    for (const a of ["placeholder", "title", "aria-label"]) {
      const v = el.getAttribute(a);
      if (v && EN[v.trim()]) el.setAttribute(a, EN[v.trim()]);
    }
}

if (LANG === "en") {
  document.documentElement.lang = "en";
  translateTree(document.body);
  // textos que mudam depois (estados, listas, avisos)
  new MutationObserver((list) => {
    for (const m of list) {
      if (m.type === "characterData") {
        const v = i18nTr(m.target.nodeValue);
        if (v !== m.target.nodeValue) m.target.nodeValue = v;
      } else {
        for (const n of m.addedNodes) {
          if (n.nodeType === 3) {
            const v = i18nTr(n.nodeValue);
            if (v !== n.nodeValue) n.nodeValue = v;
          } else if (n.nodeType === 1) translateTree(n);
        }
      }
    }
  }).observe(document.body, { childList: true, characterData: true, subtree: true });
}

// Ajustes > Tela e aparência > Idioma: troca e recarrega (a tela da cabine também)
(() => {
  const seg = $("set-lang");
  seg.querySelectorAll("button").forEach((b) => {
    b.classList.toggle("on", b.dataset.v === LANG);
    b.onclick = () => {
      if (b.dataset.v === LANG) return;
      store.set("lang", b.dataset.v);
      mirror("lang", { v: b.dataset.v });
      setTimeout(() => location.reload(), 300);
    };
  });
  if (CABIN) Native.listen("mirror", (m) => {
    try {
      const d = JSON.parse(m.json);
      if (d.kind === "lang" && d.v !== LANG) { store.set("lang", d.v); location.reload(); }
    } catch {}
  });
})();
