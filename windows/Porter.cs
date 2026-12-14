using System;
using System.Drawing;
using System.Diagnostics;
using System.IO;
using System.Text;
using System.Windows.Forms;
class Porter : Form {
    readonly TextBox basePkg=new TextBox(),updatePkg=new TextBox(),keys=new TextBox(),output=new TextBox(),log=new TextBox();
    readonly Button start=new Button(); readonly ProgressBar bar=new ProgressBar(); readonly Label phase=new Label();
    Process running;
    public Porter() {
        Text="Dragons Crown Nx - Windows NSP 포팅툴"; ClientSize=new Size(790,515); MinimumSize=new Size(806,554);
        Font=new Font("Malgun Gothic",10); BackColor=Color.FromArgb(245,247,250); StartPosition=FormStartPosition.CenterScreen;
        var root=new TableLayoutPanel{Dock=DockStyle.Fill,Padding=new Padding(22),ColumnCount=3,RowCount=9};
        root.ColumnStyles.Add(new ColumnStyle(SizeType.Absolute,135)); root.ColumnStyles.Add(new ColumnStyle(SizeType.Percent,100));root.ColumnStyles.Add(new ColumnStyle(SizeType.Absolute,92));
        for(int i=0;i<9;i++)root.RowStyles.Add(new RowStyle(i==7?SizeType.Percent:SizeType.Absolute,i==7?100:(i==0?53:i==8?45:39)));
        Controls.Add(root);
        var title=new Label{Text="Dragon's Crown Nx  |  NSP 생성",Font=new Font("Malgun Gothic",17,FontStyle.Bold),Dock=DockStyle.Fill,ForeColor=Color.FromArgb(30,45,65)};
        root.Controls.Add(title,0,0);root.SetColumnSpan(title,3);
        Add(root,1,"원본 PKG",basePkg,"PS4 PKG (*.pkg)|*.pkg",false);
        Add(root,2,"업데이트 (선택)",updatePkg,"PS4 PKG (*.pkg)|*.pkg",false);
        Add(root,3,"내 기기의 prod.keys",keys,"키 파일 (*.keys)|*.keys|모든 파일 (*.*)|*.*",false);
        Add(root,4,"출력 NSP",output,"Switch NSP (*.nsp)|*.nsp",true);
        phase.Text="준비됨  ·  대용량 텍스처 최적화 자동 적용"; phase.Dock=DockStyle.Fill; phase.TextAlign=ContentAlignment.MiddleLeft;
        root.Controls.Add(phase,0,5);root.SetColumnSpan(phase,3);
        bar.Dock=DockStyle.Fill;bar.Margin=new Padding(3,5,3,9);root.Controls.Add(bar,0,6);root.SetColumnSpan(bar,3);
        log.Multiline=true;log.ReadOnly=true;log.ScrollBars=ScrollBars.Vertical;log.Dock=DockStyle.Fill;log.BackColor=Color.White;root.Controls.Add(log,0,7);root.SetColumnSpan(log,3);
        start.Text="NSP 생성";start.Dock=DockStyle.Fill;start.BackColor=Color.FromArgb(34,78,122);start.ForeColor=Color.White;start.FlatStyle=FlatStyle.Flat;
        root.Controls.Add(start,0,8);root.SetColumnSpan(start,3);start.Click+=(s,e)=>Run();
        FormClosing+=(s,e)=>{if(running!=null&&!running.HasExited){e.Cancel=true;MessageBox.Show("NSP 생성 중에는 창을 닫지 마세요.");}};
    }
    void Add(TableLayoutPanel root,int row,string name,TextBox box,string filter,bool save){
        var label=new Label{Text=name,Dock=DockStyle.Fill,TextAlign=ContentAlignment.MiddleLeft};root.Controls.Add(label,0,row);
        box.Dock=DockStyle.Fill;box.Margin=new Padding(3,5,3,3);root.Controls.Add(box,1,row);
        var btn=new Button{Text="찾아보기",Dock=DockStyle.Fill};root.Controls.Add(btn,2,row);
        btn.Click+=(s,e)=>{using(FileDialog d=save?(FileDialog)new SaveFileDialog{DefaultExt="nsp",AddExtension=true,FileName="Dragons Crown Nx.nsp"}:new OpenFileDialog()){
            d.Filter=filter;if(d.ShowDialog()==DialogResult.OK){box.Text=d.FileName;if(box==basePkg&&output.Text.Length==0)output.Text=Path.Combine(Path.GetDirectoryName(d.FileName),"Dragons Crown Nx.nsp");}
        }};
    }
    // Windows command-line quoting: preserve whitespace, quotes and trailing backslashes.
    static string Quote(string s){
        var b=new StringBuilder("\"");int n=0;
        foreach(char c in s){if(c=='\\'){n++;continue;}if(c=='"'){b.Append('\\',n*2+1);b.Append(c);}else{b.Append('\\',n);b.Append(c);}n=0;}
        b.Append('\\',n*2);b.Append('"');return b.ToString();
    }
    void Receive(string line){
        if(String.IsNullOrEmpty(line))return;
        if(line.StartsWith("PROGRESS ")){
            var p=line.Split(' ');int stage;double done,total;
            if(p.Length==4&&Int32.TryParse(p[1],out stage)&&Double.TryParse(p[2],out done)&&Double.TryParse(p[3],out total)){
                int pct=total>0?(int)Math.Min(100,Math.Max(0,100*done/total)):0;
                bar.Value=pct;phase.Text=(stage==2?"1/3 대용량 텍스처 최적화":stage==0?"2/3 NSP 데이터 생성":"3/3 데이터 검증")+"  "+pct+"%";return;
            }
        }
        log.AppendText(line+Environment.NewLine);
    }
    void Run(){
        if(running!=null)return;
        if(!File.Exists(basePkg.Text)||!File.Exists(keys.Text)||(updatePkg.Text.Length!=0&&!File.Exists(updatePkg.Text))||String.IsNullOrWhiteSpace(output.Text)){MessageBox.Show("원본 PKG, 키 파일, 출력 경로를 확인하세요.");return;}
        if(File.Exists(output.Text)){MessageBox.Show("기존 파일을 보호하기 위해 새 NSP 이름을 지정하세요.");return;}
        string home=AppDomain.CurrentDomain.BaseDirectory;
        if(!File.Exists(Path.Combine(home,"dcp_convert.exe"))){MessageBox.Show("ZIP 전체를 압축 해제한 뒤 실행하세요.");return;}
        log.Clear();bar.Value=0;phase.Text="원본 게임 분석 중";start.Enabled=false;
        try {
            var p=new Process();p.StartInfo=new ProcessStartInfo{FileName=Path.Combine(home,"dcp_convert.exe"),Arguments=Quote(basePkg.Text)+" "+Quote(updatePkg.Text.Length==0?"-":updatePkg.Text)+" "+Quote(keys.Text)+" "+Quote(output.Text)+" "+Quote(Path.Combine(home,"assets")),UseShellExecute=false,CreateNoWindow=true,RedirectStandardOutput=true,RedirectStandardError=true,StandardOutputEncoding=Encoding.UTF8,StandardErrorEncoding=Encoding.UTF8,WorkingDirectory=home};
            p.EnableRaisingEvents=true;
            p.OutputDataReceived+=(s,e)=>{if(e.Data!=null)BeginInvoke((Action)(()=>Receive(e.Data)));};
            p.ErrorDataReceived+=(s,e)=>{if(e.Data!=null)BeginInvoke((Action)(()=>Receive(e.Data)));};
            p.Exited+=(s,e)=>BeginInvoke((Action)(()=>{p.WaitForExit();int code=p.ExitCode;running=null;p.Dispose();start.Enabled=true;phase.Text=code==0?"NSP 생성 완료":"실패 - 아래 기록을 확인하세요.";if(code==0)bar.Value=100;}));
            running=p;p.Start();p.BeginOutputReadLine();p.BeginErrorReadLine();
        }catch(Exception e){running=null;start.Enabled=true;phase.Text="실행 실패";log.AppendText(e.Message);}
    }
    [STAThread]static void Main(){Application.EnableVisualStyles();Application.SetCompatibleTextRenderingDefault(false);Application.Run(new Porter());}
}
