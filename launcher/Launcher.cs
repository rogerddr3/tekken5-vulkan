using System;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Security.Cryptography;
using System.Text.RegularExpressions;
using System.Threading.Tasks;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Markup;
using System.Windows.Media;
using System.Xml.Linq;
using Microsoft.Win32;

namespace Tekken5Launcher {
    public sealed partial class Launcher {
        readonly Window window;
        readonly string root, engine, gameFolder, runner, boot, profile;
        string iso, patch, verifiedPath;
        DateTime verifiedDate;
        bool busy;
        readonly bool legacyWideCamera;
        Process game;
        const int Reconstructed = -3, Fsr1x = -11, Fsr2x = -12, Fsr3x = -13;
        const int TemporalNative = -31, TemporalQuality = -32, TemporalPerformance = -33, TemporalBalanced = -34, TemporalUltra = -35;
        static readonly int[][] videoChoices = {
            new[]{1,2,3,4,6}, new[]{Fsr1x,Fsr2x,Fsr3x}, new[]{Reconstructed}, new[]{TemporalNative,TemporalQuality,TemporalBalanced,TemporalPerformance,TemporalUltra},
            new[]{TemporalNative-10,TemporalQuality-10,TemporalBalanced-10,TemporalPerformance-10,TemporalUltra-10}
        };
        static readonly string[][] videoLabels = {
            new[]{"1× · 640 × 448 (PS2)", "2× · 1280 × 896", "3× · 1920 × 1344", "4× · 2560 × 1792", "6× · 3840 × 2688"},
            new[]{"1× · 640 × 448", "2× · 1280 × 896", "3× · 1920 × 1344"}, new[]{"4K"},
            new[]{"Native AA (sem ampliação)", "Qualidade", "Equilibrado", "Desempenho", "Ultra desempenho"}
        };
        readonly int[] lastVideoChoice = {1, Fsr2x, Reconstructed, TemporalQuality, TemporalQuality-10};
        static readonly int[] OutputHeights = {0,720,1080,1440,2160};
        int OutputHeight { get { return OutputHeights[Math.Max(0,Find<ComboBox>("Output").SelectedIndex)]; } }
        int VideoChoice { get { return lastVideoChoice[Find<ComboBox>("Upscale").SelectedIndex]; } }
        const string DiscHash = "AEC7958A90D603DAEC0BF850F2F0EB19029CF11F";

        T Find<T>(string name) where T : FrameworkElement { return (T)window.FindName(name); }
        void Bind(string name, Action action) {
            Find<Button>(name).Click += (s,e) => { try { action(); } catch (Exception ex) { Error(ex); } };
        }
        void Error(Exception ex) { MessageBox.Show(window,ex.Message,"Tekken 5 Vulkan",MessageBoxButton.OK,MessageBoxImage.Warning); }
        void Status(string message) { Find<TextBlock>("Status").Text = message; }
        void ShowBuildProgress(bool active) {
            Find<TextBlock>("Status").Visibility = active ? Visibility.Collapsed : Visibility.Visible;
            Find<DockPanel>("BuildActivity").Visibility = active ? Visibility.Visible : Visibility.Collapsed;
            Find<ProgressBar>("BuildProgress").IsIndeterminate = active;
        }

        static string Quote(string path) { return "\"" + path + "\""; }
        bool Built { get { return File.Exists(runner) && File.Exists(boot); } }
        string PreparationMarker { get { return Path.Combine(Path.GetDirectoryName(runner),"preparo-v14.ok"); } }

        public Launcher(string directory) {
            root = directory;
            engine = Path.Combine(root,"ps2-native-recomp");
            gameFolder = Path.Combine(engine,"games","tekken5");
            runner = Path.Combine(engine,"build","native-tekken5","ps2run.exe");
            boot = Path.Combine(root,"dados-locais","files","SLUS_210.59");
            profile = Path.Combine(root,"tekken5-perfil.xml");
            using (var s = Assembly.GetExecutingAssembly().GetManifestResourceStream("Janela.xaml"))
                window = (Window)XamlReader.Load(s);
            using (var cover = Assembly.GetExecutingAssembly().GetManifestResourceStream("Capa.jpg"))
                Find<Image>("HomeCover").Source = System.Windows.Media.Imaging.BitmapFrame.Create(cover, System.Windows.Media.Imaging.BitmapCreateOptions.None, System.Windows.Media.Imaging.BitmapCacheOption.OnLoad);
            using (var icon = Assembly.GetExecutingAssembly().GetManifestResourceStream("Tekken5.ico"))
                window.Icon = System.Windows.Media.Imaging.BitmapFrame.Create(icon, System.Windows.Media.Imaging.BitmapCreateOptions.None, System.Windows.Media.Imaging.BitmapCacheOption.OnLoad);
            XElement config = new XElement("perfil");
            if (File.Exists(profile)) config = XElement.Load(profile);
            iso = (string)config.Element("iso") ?? Path.GetFullPath(Path.Combine(root,"..","SLUS-21059 (1.00).iso"));
            patch = (string)config.Element("patch") ?? "";
            var display = Find<ComboBox>("Display");
            display.ItemsSource = new[]{"Janela","Tela cheia"};
            display.SelectedIndex = (string)config.Element("tela")=="1" ? 1 : 0;
            var aspect = Find<ComboBox>("Aspect");
            aspect.ItemsSource = new[]{"16:9 · Panorâmico","4:3 · Original"};
            aspect.SelectedIndex = (string)config.Element("proporcao")=="4:3" ? 1 : 0;
            var upscale = Find<ComboBox>("Upscale");
            upscale.ItemsSource = new[]{"Desativada", "AMD FSR 1", "4K equilibrado", "AMD FSR 3.1", "AMD FSR 4.1"};
            int saved;
            int mode = 0;
            if (int.TryParse((string)config.Element("escala"),out saved)) {
                int found = Array.FindIndex(videoChoices, options => Array.IndexOf(options,saved)>=0);
                if (found>=0) { mode=found; lastVideoChoice[mode]=saved; }
            }
            int output;
            int.TryParse((string)config.Element("saidaFsr"),out output);
            SetOutputOptions(Array.IndexOf(OutputHeights,output));
            upscale.SelectedIndex=mode;
            ShowVideoChoices();
            legacyWideCamera = (string)config.Element("cameraAmpla")!="0";
            var fast = Find<CheckBox>("FastCopy");
            fast.IsChecked = (string)config.Element("filtroRapido")!="0";
            fast.Checked += (s,e)=>Persist();
            fast.Unchecked += (s,e)=>Persist();
            var vsync = Find<CheckBox>("VSync");
            vsync.IsChecked = (string)config.Element("vsync")!="0";
            vsync.Checked += (s,e)=>Persist();
            vsync.Unchecked += (s,e)=>Persist();
            display.SelectionChanged += (s,e)=>{ ShowVideoChoices(); Persist(); };
            aspect.SelectionChanged += (s,e)=>{ SetOutputOptions(Find<ComboBox>("Output").SelectedIndex); ShowVideoChoices(); Persist(); Controls(); };
            Find<ComboBox>("Output").SelectionChanged += OutputChanged;
            upscale.SelectionChanged += (s,e)=>{ ShowVideoChoices(); Persist(); };
            foreach (string name in new[]{"Inicio","Graficos","Mods","Opcoes"}) Bind(name,()=>Page(name));
            Bind("Choose",()=>ChooseDisc());
            Bind("ChoosePatch",ChoosePatch);
            Bind("DisablePatch",()=>{ patch=""; Persist(); Controls(); });
            Find<Button>("Play").Click += async (s,e)=>await Play();
            window.Closing += (s,e)=>{ if (busy) { e.Cancel=true; Status("Aguarde a operação em andamento."); } };
            Page("Inicio");
            Controls();
            Status(Built ? "Pronto para jogar" : "Selecione o disco para preparar a primeira compilação.");
            InitUpdates();
        }
        void OutputChanged(object sender, SelectionChangedEventArgs e) {
            if (((ComboBox)sender).SelectedIndex<0) return;
            ShowVideoChoices();
            Persist();
        }
        void SetOutputOptions(int index) {
            var box=Find<ComboBox>("Output");
            bool wide=Find<ComboBox>("Aspect").SelectedIndex==0;
            string[] names={"Automática (acompanha a tela)", "HD", "Full HD", "QHD", "4K UHD"};
            for(int i=1;i<OutputHeights.Length;i++){
                int height=OutputHeights[i];
                names[i]=Dimensions(height*(wide?16:4)/(wide?9:3),height)+(wide?" · "+names[i]:" · 4:3");
            }
            box.SelectionChanged-=OutputChanged;
            box.ItemsSource=names;
            box.SelectedIndex=Math.Max(index,0);
            // The constructor attaches the handler after loading the saved choices.
            if(Find<ComboBox>("Upscale").SelectedIndex>=0)box.SelectionChanged+=OutputChanged;
        }
        [System.Runtime.InteropServices.DllImport("user32.dll")]
        static extern IntPtr GetDC(IntPtr windowHandle);
        [System.Runtime.InteropServices.DllImport("user32.dll")]
        static extern int ReleaseDC(IntPtr windowHandle, IntPtr dc);
        [System.Runtime.InteropServices.DllImport("gdi32.dll")]
        static extern int GetDeviceCaps(IntPtr dc, int index);
        static string Dimensions(int w,int h){ return w+" × "+h; }
        void OutputSize(bool fixedSize,out int w,out int h) {
            bool wide=Find<ComboBox>("Aspect").SelectedIndex==0;
            double aspect=wide?16.0/9:4.0/3;
            if(fixedSize && OutputHeight!=0){
                h=OutputHeight; w=(int)Math.Round(h*aspect); return;
            }
            w=wide?1280:960; h=720;
            if(Find<ComboBox>("Display").SelectedIndex==1){
                IntPtr dc=GetDC(IntPtr.Zero);
                if(dc!=IntPtr.Zero){
                    try {
                        int mw=GetDeviceCaps(dc,118), mh=GetDeviceCaps(dc,117);
                        if(mw>0 && mh>0){w=(int)Math.Round(Math.Min(mw,mh*aspect));h=(int)Math.Round(w/aspect);}
                    } finally {ReleaseDC(IntPtr.Zero,dc);}
                }
            }
        }
        static string FsrInput(int preset,int w,int h) {
            float ratio=preset==0?1f:preset==1?1.5f:preset==2?1.7f:preset==3?2f:3f;
            return Dimensions(Math.Max(64,(int)Math.Round(w/ratio,MidpointRounding.AwayFromZero)),
                              Math.Max(64,(int)Math.Round(h/ratio,MidpointRounding.AwayFromZero)));
        }
        void ShowVideoChoices() {
            int mode=Find<ComboBox>("Upscale").SelectedIndex;
            var scale=Find<ComboBox>("Scale");
            scale.SelectionChanged-=VideoChoiceChanged;
            Find<FrameworkElement>("OutputField").Visibility=mode>=3 ? Visibility.Visible : Visibility.Collapsed;
            int w,h;OutputSize(mode>=3,out w,out h);
            scale.ItemsSource=mode>=3 ? videoLabels[3].Select((name,i)=>name+" · "+FsrInput(i,w,h)).ToArray() : videoLabels[mode];
            scale.SelectedIndex=Array.IndexOf(videoChoices[mode],lastVideoChoice[mode]);
            var label=Find<TextBlock>("ScaleLabel");
            label.Text=mode==4 ? "Modo do FSR 4.1" : mode==3 ? "Modo do FSR 3.1" : mode==1 ? "Resolução de entrada" : "Resolução interna";
            System.Windows.Automation.AutomationProperties.SetName(scale,label.Text);
            Find<FrameworkElement>("ScaleField").Visibility=mode==2 ? Visibility.Collapsed : Visibility.Visible;
            scale.SelectionChanged+=VideoChoiceChanged;
            ShowVideoDetails();
        }
        void VideoChoiceChanged(object sender, SelectionChangedEventArgs e) {
            int index=((ComboBox)sender).SelectedIndex;
            if(index<0) return;
            int mode=Find<ComboBox>("Upscale").SelectedIndex;
            lastVideoChoice[mode]=videoChoices[mode][index];
            ShowVideoDetails();
            Persist();
        }
        static int InternalScale(int choice) {
            switch(choice) {
                case TemporalNative: case TemporalQuality: case TemporalBalanced: case TemporalPerformance: case TemporalUltra: return 1; // The runtime chooses the GS scale from the drawable size.
                case Fsr1x: return 1;
                case Fsr2x: return 2;
                case Fsr3x:
                case Reconstructed: return 3;
                default: return choice;
            }
        }
        void ShowVideoDetails() {
            int mode=Find<ComboBox>("Upscale").SelectedIndex;
            int choice=mode==4 ? VideoChoice+10 : VideoChoice;
            int scale=InternalScale(choice);
            string size=(640*scale)+" × "+(448*scale);
            int w,h; OutputSize(mode>=3,out w,out h);
            string dest=Dimensions(w,h);
            int preset=Find<ComboBox>("Scale").SelectedIndex;
            string input=mode>=3 ? FsrInput(Math.Max(0,preset),w,h) : size;
            string suffix=mode>=3 && preset==0 ? "  ·  Native AA (1:1)" : "";
            Find<TextBlock>("VideoDetail").Text="Entrada "+input+"   →   Saída "+dest+suffix+
                (mode>=3 && OutputHeight!=0 ? "\nA imagem final se ajusta à tela ou à janela." : "\nA saída acompanha o tamanho da tela ou da janela.");

        }
        void Page(string name) {
            var tabs=new[]{"Inicio","Graficos","Mods","Opcoes"};
            var pages=new[]{"Home","VideoPage","Library","Settings"};
            for(int i=0;i<tabs.Length;i++) {
                bool active=tabs[i]==name;
                Find<FrameworkElement>(pages[i]).Visibility=active?Visibility.Visible:Visibility.Collapsed;
                Find<Button>(tabs[i]).Background=(Brush)new BrushConverter().ConvertFrom(active?"#8B302D":"#422127");
            }
        }
        void Persist() {
            var temp=profile+".tmp";
            try {
                new XElement("perfil",new XElement("iso",iso),new XElement("patch",patch),
                    new XElement("tela",Find<ComboBox>("Display").SelectedIndex),
                    new XElement("filtroRapido",Find<CheckBox>("FastCopy").IsChecked==true?"1":"0"),
                    new XElement("vsync",Find<CheckBox>("VSync").IsChecked==true?"1":"0"),
                    legacyWideCamera ? null : new XElement("cameraAmpla","0"),
                    new XElement("proporcao",Find<ComboBox>("Aspect").SelectedIndex==0?"16:9":"4:3"),
                    new XElement("saidaFsr",OutputHeight),new XElement("escala",VideoChoice)).Save(temp);
                if(File.Exists(profile)) File.Replace(temp,profile,null); else File.Move(temp,profile);
            } catch(Exception ex) { Error(ex); }
        }
        void Controls() {
            foreach(string id in new[]{"Play","Choose","ChoosePatch","Display","Aspect","Upscale","Scale","FastCopy","VSync","ReleaseButton"})
                Find<FrameworkElement>(id).IsEnabled=!busy && game==null;
            Find<Button>("DisablePatch").IsEnabled=!busy && game==null && patch.Length>0;
            Find<Button>("Play").Content=Built?"JOGAR":"PREPARAR JOGO";
            Find<TextBlock>("HomePack").Text="Windows x64   ·   Vulkan";
            Find<TextBlock>("Disc").Text=File.Exists(iso)?iso:"Escolha sua imagem ISO.";
            Find<TextBlock>("PatchName").Text=patch.Length==0?"Nenhum patch ativo":patch;
        }
        bool ChooseDisc() {
            var dialog=new OpenFileDialog {Filter="Imagem de disco (*.iso)|*.iso",Title="Selecionar Tekken 5 USA"};
            if(dialog.ShowDialog(window)!=true) return false;
            iso=dialog.FileName; verifiedPath=null; Persist(); Controls(); return true;
        }
        static void ValidatePatch(string path) {
            if(!File.Exists(path) || new FileInfo(path).Length>1024*1024)
                throw new IOException("Escolha um patch de dados de até 1 MB.");
            int count=0;
            foreach(string line in File.ReadLines(path)) {
                if(String.IsNullOrWhiteSpace(line)) continue;
                var m=Regex.Match(line.Trim(),@"^([01])\s+([0-9a-fA-F]{1,8})\s+([1248])\s+([0-9a-fA-F]{1,16})$");
                if(!m.Success || Convert.ToUInt32(m.Groups[2].Value,16)>(0x02000000-int.Parse(m.Groups[3].Value))
                    || m.Groups[4].Value.TrimStart('0').Length>2*int.Parse(m.Groups[3].Value))
                    throw new InvalidDataException("O arquivo precisa usar o formato patches.txt do runtime.");
                count++;
            }
            if(count==0) throw new InvalidDataException("O patch está vazio.");
        }
        void ChoosePatch() {
            var d=new OpenFileDialog {Filter="Patch de dados (*.txt)|*.txt"};
            if(d.ShowDialog(window)!=true) return;
            ValidatePatch(d.FileName); patch=d.FileName; Persist(); Controls();
        }
        async Task VerifyDisc() {
            var source=new FileInfo(iso);
            if(verifiedPath==iso && verifiedDate==source.LastWriteTimeUtc) return;
            if(source.Length!=4483547136L) throw new InvalidDataException("Esta versão exige o disco americano SLUS-21059 v1.00.");
            Status("Verificando o disco…");
            var hash=await Task.Run(()=>{ using(var f=File.OpenRead(source.FullName)) using(var sha=SHA1.Create())
                return BitConverter.ToString(sha.ComputeHash(f)).Replace("-",""); });
            if(hash!=DiscHash) throw new InvalidDataException("O conteúdo da ISO difere do disco americano SLUS-21059 v1.00.");
            verifiedPath=iso; verifiedDate=source.LastWriteTimeUtc;
        }
        bool NeedsPreparation() {
            string marker=PreparationMarker;
            if (!File.Exists(marker)) return true;
            var known=new System.Collections.Generic.HashSet<string>(File.ReadAllLines(marker),StringComparer.OrdinalIgnoreCase);
            using(var sha=SHA256.Create()) {
                foreach(string unit in new[]{"vu0","vu1"}) {
                    string dir=Path.Combine(gameFolder,unit);
                    if (!Directory.Exists(dir)) continue;
                    foreach(string file in Directory.GetFiles(dir,"*.bin")) {
                        using(var input=File.OpenRead(file)) {
                            string entry=unit+"/"+Path.GetFileName(file)+" "+BitConverter.ToString(sha.ComputeHash(input)).Replace("-","");
                            if (!known.Remove(entry)) return true;
                        }
                    }
                }
            }
            return known.Count!=0;
        }
        void Build(bool optimize) {
            var script=Path.Combine(root,optimize?"Compilar-Tekken5.ps1":"Preparar-Projeto.ps1");
            if(!File.Exists(script)) throw new FileNotFoundException("Extraia todos os arquivos do pacote antes de preparar o jogo.",script);
            var info=new ProcessStartInfo("powershell.exe","-NoProfile -NonInteractive -ExecutionPolicy Bypass -File "+Quote(script)+" -Iso "+Quote(iso)+(optimize?" -Otimizar":""))
                {WorkingDirectory=root,UseShellExecute=false,CreateNoWindow=true,RedirectStandardOutput=true,RedirectStandardError=true};
            using(var log=new StreamWriter(Path.Combine(root,"compilacao.log"),false))
            using(var process=new Process {StartInfo=info}) {
                DataReceivedEventHandler output=(s,e)=>{ if(e.Data!=null) lock(log) {log.WriteLine(e.Data); log.Flush();} };
                process.OutputDataReceived+=output; process.ErrorDataReceived+=output;
                process.Start(); process.BeginOutputReadLine(); process.BeginErrorReadLine(); process.WaitForExit();
                if(process.ExitCode!=0 || !Built) throw new IOException("Falha ao preparar o jogo. Consulte compilacao.log na pasta do launcher.");
            }
        }
        async Task Play() {
            if(busy || game!=null) return;
            if(!File.Exists(iso) && !ChooseDisc()) return;
            busy=true; Controls();
            try {
                await VerifyDisc();
                bool fsr41=Find<ComboBox>("Upscale").SelectedIndex==4;
                int choice=fsr41 ? VideoChoice+10 : VideoChoice;
                bool reconstruct=choice==Reconstructed;
                bool fsr=choice==Fsr1x || choice==Fsr2x || choice==Fsr3x;
                int scale=InternalScale(choice);
                if(!Built) {
                    ShowBuildProgress(true);
                    try { await Task.Run(()=>Build(false)); }
                    finally { ShowBuildProgress(false); }
                } else if(await Task.Run((Func<bool>)NeedsPreparation)) {
                    Status("Preparando o renderer e os programas de luta antes de jogar. Detalhes em compilacao.log.");
                    try { await Task.Run(()=>Build(true)); }
                    catch(IOException) {
                        if(!Built || !File.Exists(PreparationMarker)) throw;
                    }
                }
                if(patch.Length>0) ValidatePatch(patch);
                foreach(var folder in new[]{"vu0","vu1"}) Directory.CreateDirectory(Path.Combine(gameFolder,folder));
                bool wide=Find<ComboBox>("Aspect").SelectedIndex==0;
                // The SLUS-21059 screen setting is the high byte of the options word.
                // Keep the other three option bytes and the user's separate mod intact.
                string aspectPatch=Path.Combine(gameFolder,wide?"launcher-16x9.txt":"launcher-4x3.txt");
                File.WriteAllText(aspectPatch,wide?"1 003E453B 1 01\n":"1 003E453B 1 00\n",System.Text.Encoding.ASCII);
                string args=Quote(boot)+" --disc "+Quote(iso)+" --game-dir "+Quote(gameFolder)+" --memcard "+Quote(SaveStorage.CardPath(gameFolder))
                    +(Find<ComboBox>("Display").SelectedIndex==1?" --fullscreen":" --window")
                    +(wide?" --widescreen":"")+(patch.Length==0?"":" --patches "+Quote(patch))+" --patches "+Quote(aspectPatch);
                var info=new ProcessStartInfo(runner,args){UseShellExecute=false,WorkingDirectory=root};
                info.EnvironmentVariables["TK5_WIDE_CAMERA"]=legacyWideCamera?"1":"0";
                info.EnvironmentVariables.Remove("PS2_AUTOSAVE_PATH");
                info.EnvironmentVariables["PS2_GPU_BACKEND"]="vulkan";
                info.EnvironmentVariables["PS2_PRESENT_MODE"]=Find<CheckBox>("VSync").IsChecked==true?"fifo":"immediate";
                info.EnvironmentVariables["PS2_GPU_HW"]=scale==1?"1":"0";
                info.EnvironmentVariables["PS2_SCALE"]=scale.ToString();
                info.EnvironmentVariables["TK5_FAST_COPY"]=scale>=3 && Find<CheckBox>("FastCopy").IsChecked==true?"1":"0";
                info.EnvironmentVariables.Remove("TK5_FSR_OUTPUT_HEIGHT");
                if(Find<ComboBox>("Upscale").SelectedIndex>=3 && OutputHeight!=0)
                    info.EnvironmentVariables["TK5_FSR_OUTPUT_HEIGHT"]=OutputHeight.ToString();
                if(fsr41){
                    string layer=Path.Combine(root,"patches","fsr41");
                    foreach(var file in new[]{"tekken_fsr41.json","tekken_fsr41.dll","amd_fidelityfx_loader_vk.dll","amd_fidelityfx_upscaler_vk.dll"})
                        if(!File.Exists(Path.Combine(layer,file)))throw new IOException("Falta um componente do FSR 4.1: "+file);
                    info.EnvironmentVariables["TK5_FSR41"]="1";
                    foreach(var item in new[]{new[]{"VK_ADD_LAYER_PATH",layer},new[]{"VK_INSTANCE_LAYERS","VK_LAYER_TK5_fsr41"}}){
                        string old=info.EnvironmentVariables[item[0]];
                        info.EnvironmentVariables[item[0]]=String.IsNullOrEmpty(old)?item[1]:item[1]+";"+old;
                    }
                } else info.EnvironmentVariables.Remove("TK5_FSR41");
                if(Find<ComboBox>("Upscale").SelectedIndex>=3){
                    info.EnvironmentVariables["TK5_FSR31"]=choice==TemporalNative?"native":choice==TemporalQuality?"quality":choice==TemporalBalanced?"balanced":choice==TemporalUltra?"ultra":"performance";
                    info.EnvironmentVariables["TK5_FSR31_DIR"]=Path.Combine(root,"patches","fsr31");
                    info.EnvironmentVariables["TK5_FAST_COPY"]=Find<CheckBox>("FastCopy").IsChecked==true?"1":"0";
                    info.EnvironmentVariables["PS2_GPU_HW"]="0";
                } else {
                    info.EnvironmentVariables.Remove("TK5_FSR31");
                    info.EnvironmentVariables.Remove("TK5_FSR31_DIR");
                }
                info.EnvironmentVariables["TK5_FSR1"]=fsr?"1":"0";
                info.EnvironmentVariables["TK5_RECONSTRUCT"]=reconstruct?"1":"0";
                info.EnvironmentVariables["PS2_WINDOW_TITLE"]="Tekken 5 - Vulkan";
                info.EnvironmentVariables["TK5_VU_CACHE_ONLY"]="1";
                info.EnvironmentVariables["PS2_EE_LIVE_BG"]="0";
                info.EnvironmentVariables["PS2_VU_CXX"]=Path.Combine(engine,"tools","toolchain","llvm-mingw-20260908-ucrt-x86_64","bin","clang++.exe");
                game=Process.Start(info);
                game.Exited+=(s,e)=>window.Dispatcher.BeginInvoke(new Action(()=>{
                    int code=game.ExitCode; game.Dispose(); game=null; Controls(); window.WindowState=WindowState.Normal;
                    Status(code==0?"Pronto para jogar":"O jogo encerrou com erro. Consulte games/tekken5/logs.");
                }));
                game.EnableRaisingEvents=true;
                window.WindowState=WindowState.Minimized; Status("Jogo em execução");
            } catch(Exception ex) { Status("Não foi possível iniciar o jogo."); Error(ex); }
            finally { busy=false; Controls(); }
        }
    }
}
