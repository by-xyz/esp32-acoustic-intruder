package id.tempolong.monitor;

import android.app.*;
import android.content.*;
import android.os.*;
import android.security.keystore.*;
import android.util.Base64;
import org.eclipse.paho.client.mqttv3.*;
import org.eclipse.paho.client.mqttv3.persist.MemoryPersistence;
import org.json.*;
import java.nio.charset.StandardCharsets;
import java.security.KeyStore;
import java.util.*;
import java.util.concurrent.*;
import javax.crypto.*;
import javax.crypto.spec.GCMParameterSpec;

public final class Monitor extends Service {
    static final String ALERT="alarm", LIVE="connection";
    static volatile Monitor instance;
    static volatile String phase="Terputus";
    static volatile JSONObject current;
    static volatile long received;
    // Simpan ringkasan per detik selama aplikasi berada di latar belakang.
    private final ArrayDeque<double[]> series=new ArrayDeque<>();
    private long lastBoot=-1;
    private synchronized void remember(JSONObject x){
        long boot=x.optLong("boot");
        if(lastBoot!=boot || x.optString("state").equals("SETTLING"))series.clear();
        lastBoot=boot;
        long now=SystemClock.elapsedRealtime();
        double ratio=x.optDouble("ratio",0);
        if(!series.isEmpty() && now-series.peekLast()[0]<500){
            ratio=Math.max(series.removeLast()[1],ratio);
        }
        series.addLast(new double[]{now,ratio});
        while(series.size()>120 || now-series.peekFirst()[0]>60000)series.removeFirst();
    }
    synchronized JSONArray points(){
        long now=SystemClock.elapsedRealtime();
        JSONArray out=new JSONArray();
        for(double[] sample:series){
            long age=now-(long)sample[0];
            if(age<=60000)out.put(new JSONArray().put(age).put((Object)sample[1]));
        }
        return out;
    }
    static final String PREF="tempolong";
    static SharedPreferences prefs(Context c){return c.getSharedPreferences(PREF,MODE_PRIVATE);}
    static boolean fresh(){return current!=null && SystemClock.elapsedRealtime()-received<7000;}
    static NotificationManager manager(Context c){return c.getSystemService(NotificationManager.class);}
    static void channels(Context c){
        NotificationChannel service=new NotificationChannel(LIVE,"Koneksi ESP32",NotificationManager.IMPORTANCE_LOW);
        service.setShowBadge(false);
        NotificationChannel alarm=new NotificationChannel(ALERT,"Alarm akustik",NotificationManager.IMPORTANCE_HIGH);
        alarm.enableVibration(true);
        alarm.setDescription("Deteksi suara dari ESP32 dan uji notifikasi");
        manager(c).createNotificationChannels(Arrays.asList(service,alarm));
    }
    static Notification.Builder base(Context c,String channel){
        Intent open=new Intent(c,MainActivity.class).setFlags(Intent.FLAG_ACTIVITY_SINGLE_TOP|Intent.FLAG_ACTIVITY_CLEAR_TOP);
        return new Notification.Builder(c,channel).setSmallIcon(R.drawable.wave)
            .setContentIntent(PendingIntent.getActivity(c,0,open,PendingIntent.FLAG_IMMUTABLE|PendingIntent.FLAG_UPDATE_CURRENT))
            .setColor(0xff08786b).setVisibility(Notification.VISIBILITY_PRIVATE);
    }
    static void alert(Context c,String room,double ratio,double eta,boolean test){
        String text=test?"Notifikasi Tempolong berfungsi di ponsel ini.":String.format(Locale.forLanguageTag("id-ID"),
            "%s · Rasio %.2f melewati ambang %.2f",room,ratio,eta);
        Notification note=base(c,ALERT).setCategory(Notification.CATEGORY_ALARM).setAutoCancel(true)
            .setContentTitle(test?"Uji notifikasi":"Aktivitas akustik terdeteksi")
            .setContentText(text).setStyle(new Notification.BigTextStyle().bigText(text)).build();
        if(manager(c).areNotificationsEnabled()) manager(c).notify(test?2:3,note);
    }
    private Notification serviceNote(){
        return base(this,LIVE).setOngoing(true).setOnlyAlertOnce(true)
            .setContentTitle("Tempolong · "+room).setContentText(phase).build();
    }
    // Sandi disimpan terenkripsi dengan kunci khusus instalasi ini.
    static String password(String value,boolean encrypt)throws Exception{
        KeyStore store=KeyStore.getInstance("AndroidKeyStore");
        store.load(null);
        String name="tempolong-password";
        if(!store.containsAlias(name)){
            KeyGenerator g=KeyGenerator.getInstance("AES","AndroidKeyStore");
            g.init(new KeyGenParameterSpec.Builder(name,KeyProperties.PURPOSE_ENCRYPT|KeyProperties.PURPOSE_DECRYPT)
                .setBlockModes("GCM").setEncryptionPaddings("NoPadding").build());
            g.generateKey();
        }
        Cipher cipher=Cipher.getInstance("AES/GCM/NoPadding");
        java.security.Key key=store.getKey(name,null);
        if(encrypt){
            cipher.init(Cipher.ENCRYPT_MODE,key);
            return Base64.encodeToString(cipher.getIV(),Base64.NO_WRAP)+"."+Base64.encodeToString(
                cipher.doFinal(value.getBytes(StandardCharsets.UTF_8)),Base64.NO_WRAP);
        }
        String[] p=value.split("\\.");
        cipher.init(Cipher.DECRYPT_MODE,key,new GCMParameterSpec(128,Base64.decode(p[0],0)));
        return new String(cipher.doFinal(Base64.decode(p[1],0)),StandardCharsets.UTF_8);
    }

    private final ScheduledExecutorService io=Executors.newSingleThreadScheduledExecutor();
    private volatile MqttAsyncClient client;
    private String room="ESP32",topic,historyKey;
    private long nextRetry;
    private boolean subscribed;
    private void update(String label){
        if(instance!=this || label.equals(phase))return;
        phase=label;
        manager(this).notify(1,serviceNote());
    }
    private void runIO(Runnable fn){
        try {io.execute(fn);}catch(RejectedExecutionException ignored){}
    }
    @Override public IBinder onBind(Intent i){return null;}
    @Override public void onCreate(){
        super.onCreate();
        channels(this);
        instance=this;
        phase="Menghubungkan…";
        startForeground(1,serviceNote());
        io.scheduleWithFixedDelay(this::watch,1,1,TimeUnit.SECONDS);
    }
    @Override public int onStartCommand(Intent intent,int flags,int id){
        runIO(()->{
            closeConnection();
            nextRetry=0;
            watch();
        });
        return START_STICKY;
    }
    private void closeConnection(){
        MqttAsyncClient old=client;
        client=null;
        subscribed=false;
        current=null;
        synchronized(this){series.clear();}
        if(old!=null){
            try{old.disconnectForcibly(0,500,false);}catch(Exception ignored){}
            try{old.close(true);}catch(Exception ignored){}
        }
    }
    private void watch(){
        if(instance!=this)return;
        if(client!=null && client.isConnected() && subscribed){
            if(!fresh()){current=null;update("Menunggu ESP32");}
            return;
        }
        if(SystemClock.elapsedRealtime()<nextRetry)return;
        closeConnection();
        try {
            SharedPreferences sp=prefs(this);
            JSONObject cfg=new JSONObject(sp.getString("config","{}"));
            room=cfg.getString("room");
            topic="tempolong/"+cfg.getString("device")+"/";
            historyKey=MainActivity.historyKey(cfg);
            String url=(cfg.getBoolean("tls")?"ssl":"tcp")+"://"+cfg.getString("host")+":"+cfg.getInt("port");
            MqttAsyncClient link=new MqttAsyncClient(url,"tmp-"+UUID.randomUUID().toString().substring(0,16),new MemoryPersistence());
            client=link;
            MqttConnectOptions opt=new MqttConnectOptions();
            opt.setMqttVersion(MqttConnectOptions.MQTT_VERSION_3_1_1);
            opt.setUserName(cfg.getString("user"));
            opt.setPassword(password(sp.getString("secret",""),false).toCharArray());
            opt.setConnectionTimeout(6);
            opt.setKeepAliveInterval(15);
            opt.setCleanSession(true);
            opt.setHttpsHostnameVerificationEnabled(true);
            link.setCallback(new MqttCallback(){
                public void connectionLost(Throwable cause){
                    runIO(()->{if(client==link){current=null;subscribed=false;update("Koneksi terputus");}});
                }
                public void deliveryComplete(IMqttDeliveryToken token){}
                public void messageArrived(String name,MqttMessage msg){
                    if(msg.isRetained() || msg.getPayload().length>2048)return;
                    String data=new String(msg.getPayload(),StandardCharsets.UTF_8);
                    runIO(()->{if(client==link && instance==Monitor.this)handle(name,data);});
                }
            });
            update("Menghubungkan…");
            link.connect(opt).waitForCompletion(9500);
            IMqttToken subscription=link.subscribe(new String[]{topic+"status",topic+"event"},new int[]{0,1});
            subscription.waitForCompletion(6000);
            for(int code:subscription.getGrantedQos()) if(code>2)throw new MqttException(5);
            subscribed=true;
            update("Menunggu ESP32");
        }catch(Exception e){
            closeConnection();
            int code=e instanceof MqttException ? ((MqttException)e).getReasonCode():0;
            update(code==4||code==5?"Akses ditolak · cek akun":"Broker tidak terjangkau");
            nextRetry=SystemClock.elapsedRealtime()+6000;
            android.util.Log.w("Tempolong","MQTT "+code+" / "+e.getClass().getSimpleName());
        }
    }

    private void handle(String name,String data){
        try{
            JSONObject x=new JSONObject(data);
            if(name.equals(topic+"status")){
                String state=x.getString("state");
                if(state.equals("OFFLINE")){current=null;update("ESP32 offline");return;}
                if(!state.matches("SETTLING|CALIBRATING|READY|FAULT"))return;
                x.getLong("boot");x.getLong("ms");x.getDouble("ratio");x.getDouble("eta");
                received=SystemClock.elapsedRealtime();
                remember(x);
                current=x;
                update(state.equals("FAULT")?"Gangguan sensor":!state.equals("READY")?"Kalibrasi berlangsung":
                    x.getInt("armed")==1?"Pemantauan aktif":"ESP32 siap");
            } else if(name.equals(topic+"event")){
                String kind=x.getString("type"),id=x.getString("id");
                if(!kind.matches("ARM|DISARM|DETECTED|TEST_ALARM|CALIBRATED|FAULT|BOOT") || !id.matches("[0-9]+-[0-9]+"))return;
                SharedPreferences sp=prefs(this);
                JSONArray old=new JSONArray(sp.getString(historyKey,"[]"));
                for(int i=0;i<old.length();i++)if(old.getJSONObject(i).getString("id").equals(id))return;
                x.put("time",System.currentTimeMillis());
                JSONArray fresh=new JSONArray().put(x);
                for(int i=0;i<Math.min(199,old.length());i++)fresh.put(old.get(i));
                sp.edit().putString(historyKey,fresh.toString()).apply();
                if(kind.equals("DETECTED"))alert(this,room,x.getDouble("ratio"),x.getDouble("eta"),false);
            }
        }catch(Exception e){android.util.Log.w("Tempolong","Pesan tidak valid");}
    }
    void send(String action){
        JSONObject atClick=current;
        if(atClick==null || !fresh() || !action.matches("ARM|DISARM|CALIBRATE|TEST"))return;
        runIO(()->{
            if(!fresh() || client==null || !client.isConnected() || current==null ||
               current.optLong("boot")!=atClick.optLong("boot"))return;
            try{
                String body=atClick.getLong("boot")+":"+atClick.getLong("ms")+":"+action;
                client.publish(topic+"cmd",body.getBytes(StandardCharsets.US_ASCII),1,false);
            }catch(Exception ignored){update("Perintah gagal");}
        });
    }
    @Override public void onDestroy(){
        instance=null;
        current=null;
        phase="Terputus";
        runIO(this::closeConnection);
        io.shutdown();
        stopForeground(STOP_FOREGROUND_REMOVE);
        super.onDestroy();
    }
}
