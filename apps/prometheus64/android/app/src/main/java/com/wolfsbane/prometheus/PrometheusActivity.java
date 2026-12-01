package com.wolfsbane.prometheus;

import android.app.Activity;
import android.content.ClipData;
import android.content.ContentResolver;
import android.content.Intent;
import android.database.Cursor;
import android.net.Uri;
import android.provider.OpenableColumns;

import java.io.File;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.io.OutputStream;
import java.util.ArrayList;
import java.util.List;

import org.libsdl.app.SDLActivity;

/**
 * The app's one activity: SDL's, which runs the app's native code (libmain.so, with SDL built in),
 * plus Android's file picker for adding games, saves and key files (android.cpp asks for it).
 */
public class PrometheusActivity extends SDLActivity {
  private static final int PICK_REQUEST = 0x5050;
  private static int pickCode;
  private static String pickDest;

  @Override
  protected void onCreate(android.os.Bundle savedInstanceState) {
    // Android sometimes closes the activity and opens it again (right after an install, when the
    // app's resources are rearranged: a change no app can opt out of). SDL then carries on in the new
    // one instead of closing the app (SDL's hint, read from the environment).
    try {
      android.system.Os.setenv("SDL_ANDROID_ALLOW_RECREATE_ACTIVITY", "1", true);
    } catch (Exception ignored) {
    }
    super.onCreate(savedInstanceState);
  }

  @Override
  protected String[] getLibraries() {
    return new String[] {"main"};  // SDL is built into the app's library
  }

  /** The app's command line: none normally; tests pass one (the intent's string array "args"). */
  @Override
  protected String[] getArguments() {
    String[] args = getIntent() != null ? getIntent().getStringArrayExtra("args") : null;
    return args != null ? args : new String[0];
  }

  // Why Android closes the activity, in the log: SDL can't start twice in one process, so a change
  // that recreates the activity (one the manifest doesn't list) ends the app.
  @Override
  protected void onDestroy() {
    android.util.Log.v("Prometheus", "onDestroy: finishing " + isFinishing() + ", changing configurations 0x"
        + Integer.toHexString(getChangingConfigurations()));
    super.onDestroy();
  }

  @Override
  public void onConfigurationChanged(android.content.res.Configuration config) {
    android.util.Log.v("Prometheus", "configuration changed: " + config);
    super.onConfigurationChanged(config);
  }

  /** A short buzz for a touch control (the app's touch-control vibration). */
  public static void vibrate(int milliseconds) {
    Activity activity = (Activity) getContext();
    if (activity == null) return;
    try {
      android.os.Vibrator v;
      if (android.os.Build.VERSION.SDK_INT >= 31) {
        android.os.VibratorManager vm = (android.os.VibratorManager) activity.getSystemService(VIBRATOR_MANAGER_SERVICE);
        v = vm.getDefaultVibrator();
      } else {
        v = (android.os.Vibrator) activity.getSystemService(VIBRATOR_SERVICE);
      }
      if (v == null || !v.hasVibrator()) return;
      v.vibrate(android.os.VibrationEffect.createOneShot(milliseconds, android.os.VibrationEffect.DEFAULT_AMPLITUDE));
    } catch (Exception ignored) {
    }
  }

  /** Back on the library: to the background, as other apps do. */
  public static void moveToBackground() {
    final Activity activity = (Activity) getContext();
    if (activity != null) activity.runOnUiThread(() -> activity.moveTaskToBack(true));
  }

  /** 0: turns with the phone (if the phone's rotation lock allows); 1: sideways; 2: upright. */
  public static void setOrientationMode(final int mode) {
    final Activity activity = (Activity) getContext();
    if (activity == null) return;
    activity.runOnUiThread(() -> activity.setRequestedOrientation(
        mode == 1 ? android.content.pm.ActivityInfo.SCREEN_ORIENTATION_SENSOR_LANDSCAPE
        : mode == 2 ? android.content.pm.ActivityInfo.SCREEN_ORIENTATION_SENSOR_PORTRAIT
        : android.content.pm.ActivityInfo.SCREEN_ORIENTATION_FULL_USER));
  }

  /** Opens the picker; the files picked are copied into {@code dest} and reported back. */
  public static void pickFiles(final int code, final boolean multiple, final String dest) {
    final Activity activity = (Activity) getContext();
    if (activity == null) return;
    activity.runOnUiThread(() -> {
      pickCode = code;
      pickDest = dest;
      Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT);
      intent.addCategory(Intent.CATEGORY_OPENABLE);
      intent.setType("*/*");
      intent.putExtra(Intent.EXTRA_ALLOW_MULTIPLE, multiple);
      try {
        activity.startActivityForResult(intent, PICK_REQUEST);
      } catch (Exception e) {
        nativeFilesPicked(code, "");
      }
    });
  }

  @Override
  protected void onActivityResult(int requestCode, int resultCode, Intent data) {
    if (requestCode != PICK_REQUEST) {
      super.onActivityResult(requestCode, resultCode, data);
      return;
    }
    final int code = pickCode;
    final String dest = pickDest;
    final List<Uri> uris = new ArrayList<>();
    if (resultCode == RESULT_OK && data != null) {
      ClipData clip = data.getClipData();
      if (clip != null) {
        for (int i = 0; i < clip.getItemCount(); i++) uris.add(clip.getItemAt(i).getUri());
      } else if (data.getData() != null) {
        uris.add(data.getData());
      }
    }
    // Copying a game can take a moment: not on the screen's thread.
    new Thread(() -> {
      StringBuilder paths = new StringBuilder();
      ContentResolver resolver = getContentResolver();
      for (Uri uri : uris) {
        String name = displayName(resolver, uri);
        File out = new File(dest, name);
        try (InputStream in = resolver.openInputStream(uri); OutputStream os = new FileOutputStream(out)) {
          if (in == null) continue;
          byte[] buffer = new byte[1 << 16];
          int n;
          while ((n = in.read(buffer)) > 0) os.write(buffer, 0, n);
        } catch (Exception e) {
          out.delete();
          continue;
        }
        if (paths.length() > 0) paths.append('\n');
        paths.append(out.getAbsolutePath());
      }
      nativeFilesPicked(code, paths.toString());
    }).start();
  }

  /** The file's own name (a picked file comes as a content:// link), made safe as a file name. */
  private static String displayName(ContentResolver resolver, Uri uri) {
    String name = null;
    try (Cursor c = resolver.query(uri, new String[] {OpenableColumns.DISPLAY_NAME}, null, null, null)) {
      if (c != null && c.moveToFirst()) name = c.getString(0);
    } catch (Exception ignored) {
    }
    if (name == null || name.isEmpty()) name = uri.getLastPathSegment();
    if (name == null || name.isEmpty()) name = "picked";
    return name.replaceAll("[/\\\\:*?\"<>|]", "_");
  }

  private static native void nativeFilesPicked(int code, String paths);
}
