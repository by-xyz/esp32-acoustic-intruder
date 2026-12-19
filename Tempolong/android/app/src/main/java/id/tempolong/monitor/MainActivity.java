package id.tempolong.monitor;

import android.app.*;
import android.content.*;
import android.os.*;
import android.provider.Settings;
import android.view.*;
import android.webkit.*;
import android.widget.Toast;
import android.net.Uri;
import android.graphics.Insets;
import org.json.*;
import java.io.*;
import java.nio.charset.StandardCharsets;
import java.util.Locale;

public final class MainActivity extends Activity {
    private WebView view;
    private static final String ORIGIN="https://app.tempolong.invalid/";
    private SharedPreferences prefs;
    private String csv;

    static String historyKey(JSONObject cfg){
        return "log/"+cfg.optString("host")+":"+cfg.optInt("port")+"/"+cfg.optString("device");
    }
    @Override public void onCreate(Bundle state){
        super.onCreate(state);
        prefs=Monitor.prefs(this);
        Monitor.channels(this);
        view=new WebView(this);
        android.widget.FrameLayout root=new android.widget.FrameLayout(this);
        root.addView(view);
        if(Build.VERSION.SDK_INT>=30){
            getWindow().setDecorFitsSystemWindows(false);
            root.setOnApplyWindowInsetsListener((v,in)->{
                Insets pad=in.getInsets(WindowInsets.Type.systemBars()|WindowInsets.Type.displayCutout()|WindowInsets.Type.ime());
                v.setPadding(pad.left,pad.top,pad.right,pad.bottom);
                return WindowInsets.CONSUMED;
            });
        }
        setContentView(root);
        view.getSettings().setJavaScriptEnabled(true);
        view.getSettings().setAllowFileAccess(false);
        view.getSettings().setAllowContentAccess(false);
        view.getSettings().setBlockNetworkLoads(true);
        view.setWebViewClient(new WebViewClient(){
            @Override public boolean shouldOverrideUrlLoading(WebView v,WebResourceRequest r){return true;}
            @Override public WebResourceResponse shouldInterceptRequest(WebView v,WebResourceRequest req){
                String url=req.getUrl().toString();
                if(url.startsWith(ORIGIN)){
                    String file=url.substring(ORIGIN.length());
                    String type=switch(file){
                        case "index.html" -> "text/html";
                        case "style.css" -> "text/css";
                        case "app.js" -> "application/javascript";
                        case "home.svg" -> "image/svg+xml";
                        default -> null;
                    };
                    if(type!=null)try{
                        return new WebResourceResponse(type,"UTF-8",getAssets().open(file));
                    }catch(IOException ignored){}
                }
                return new WebResourceResponse("text/plain","UTF-8",null);
            }
        });
        view.addJavascriptInterface(new Bridge(),"Phone");
        view.loadUrl(ORIGIN+"index.html");
    }
    private boolean permitted(){
        return Monitor.manager(this).areNotificationsEnabled() &&
            Monitor.manager(this).getNotificationChannel(Monitor.ALERT).getImportance()!=NotificationManager.IMPORTANCE_NONE;
    }
    private void permission(){
        if(Build.VERSION.SDK_INT>=33 && checkSelfPermission(android.Manifest.permission.POST_NOTIFICATIONS)!=0)
            requestPermissions(new String[]{android.Manifest.permission.POST_NOTIFICATIONS},7);
    }
    private void toast(String text){runOnUiThread(()->Toast.makeText(this,text,Toast.LENGTH_LONG).show());}

    public class Bridge {
        @JavascriptInterface public String info(){
            try{
                JSONObject cfg=new JSONObject(prefs.getString("config","{}"));
                Monitor service=Monitor.instance;
                return new JSONObject().put("config",cfg).put("saved",prefs.contains("secret"))
                    .put("series",service!=null && Monitor.fresh()?service.points():new JSONArray())
                    .put("running",Monitor.instance!=null).put("phase",Monitor.phase).put("allowed",permitted())
                    .put("data",Monitor.fresh()?Monitor.current:JSONObject.NULL)
                    .put("history",new JSONArray(prefs.getString(historyKey(cfg),"[]"))).toString();
            }catch(Exception e){return "{}";}
        }
        @JavascriptInterface public String start(String config,String pass){
            try{
                JSONObject cfg=new JSONObject(config);
                String host=cfg.getString("host"),device=cfg.getString("device");
                int port=cfg.getInt("port");
                if(!host.matches("[a-zA-Z0-9.-]{1,253}") || !device.matches("[a-zA-Z0-9_-]{1,32}")
                    || port<1 || port>65535 || cfg.getString("room").trim().isEmpty() ||
                    cfg.getString("user").trim().isEmpty())return "Lengkapi alamat, akun, dan ID perangkat.";
                if(!cfg.getBoolean("tls") && (!host.matches("(10\\.|192\\.168\\.|172\\.(1[6-9]|2[0-9]|3[01])\\.).+")
                    || !android.util.Patterns.IP_ADDRESS.matcher(host).matches()))
                    return "Gunakan TLS untuk broker di luar jaringan privat.";
                JSONObject old=new JSONObject(prefs.getString("config","{}"));
                boolean same=host.equals(old.optString("host")) && port==old.optInt("port") &&
                    cfg.getBoolean("tls")==old.optBoolean("tls") && cfg.getString("user").equals(old.optString("user"));
                if(pass.isEmpty() && (!same || !prefs.contains("secret")))return "Masukkan sandi broker untuk koneksi ini.";
                SharedPreferences.Editor edit=prefs.edit().putString("config",cfg.toString());
                if(!pass.isEmpty())edit.putString("secret",Monitor.password(pass,true));
                edit.apply();
                runOnUiThread(()->{
                    permission();
                    startForegroundService(new Intent(MainActivity.this,Monitor.class));
                });
                return "";
            }catch(Exception e){return "Tidak bisa menyimpan konfigurasi. Periksa isian.";}
        }
        @JavascriptInterface public void stop(){
            runOnUiThread(()->stopService(new Intent(MainActivity.this,Monitor.class)));
        }
        @JavascriptInterface public void command(String action){
            Monitor m=Monitor.instance;
            if(m!=null)m.send(action);
        }
        @JavascriptInterface public void test(){
            runOnUiThread(()->{
                if(permitted())Monitor.alert(MainActivity.this,"",0,0,true);
                else if(Build.VERSION.SDK_INT>=33 && checkSelfPermission(android.Manifest.permission.POST_NOTIFICATIONS)!=0 &&
                        !prefs.getBoolean("asked",false)){
                    prefs.edit().putBoolean("asked",true).apply();permission();
                }else{
                    Intent intent=new Intent(Settings.ACTION_APP_NOTIFICATION_SETTINGS)
                        .putExtra(Settings.EXTRA_APP_PACKAGE,getPackageName());
                    startActivity(intent);
                }
            });
        }
        @JavascriptInterface public void exportLog(){
            try{
                JSONObject cfg=new JSONObject(prefs.getString("config","{}"));
                JSONArray a=new JSONArray(prefs.getString(historyKey(cfg),"[]"));
                if(a.length()==0)return;
                StringBuilder out=new StringBuilder("received_unix_ms,uptime_ms,event,ratio,threshold\r\n");
                for(int i=a.length()-1;i>=0;i--){
                    JSONObject row=a.getJSONObject(i);
                    out.append(String.format(Locale.ROOT,"%d,%d,%s,%.4f,%.4f\r\n",row.getLong("time"),
                        row.getLong("ms"),row.getString("type"),row.getDouble("ratio"),row.getDouble("eta")));
                }
                csv=out.toString();
                runOnUiThread(()->startActivityForResult(new Intent(Intent.ACTION_CREATE_DOCUMENT)
                    .addCategory(Intent.CATEGORY_OPENABLE).setType("text/csv")
                    .putExtra(Intent.EXTRA_TITLE,"Tempolong-riwayat.csv"),9));
            }catch(Exception e){toast("Tidak dapat membaca riwayat.");}
        }
    }
    @Override protected void onActivityResult(int code,int result,Intent data){
        super.onActivityResult(code,result,data);
        if(code!=9 || result!=RESULT_OK || data==null || csv==null)return;
        try(OutputStream os=getContentResolver().openOutputStream(data.getData())){
            os.write(csv.getBytes(StandardCharsets.UTF_8));toast("Riwayat berhasil disimpan.");
        }catch(Exception e){toast("Penyimpanan gagal.");}
    }
    @Override protected void onDestroy(){
        view.removeJavascriptInterface("Phone");
        view.destroy();
        super.onDestroy();
    }
}
