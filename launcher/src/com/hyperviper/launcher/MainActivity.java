// SPDX-License-Identifier: GPL-3.0-or-later
package com.hyperviper.launcher;

import android.animation.ObjectAnimator;
import android.animation.ValueAnimator;
import android.app.Activity;
import android.content.ClipData;
import android.content.ClipboardManager;
import android.content.SharedPreferences;
import android.content.res.ColorStateList;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.RippleDrawable;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.text.Editable;
import android.text.TextWatcher;
import android.view.Gravity;
import android.view.View;
import android.view.animation.DecelerateInterpolator;
import android.widget.EditText;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
import android.widget.ScrollView;
import android.widget.Switch;
import android.widget.TextView;

import java.io.File;
import java.io.FileNotFoundException;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.PrintWriter;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Paths;
import java.security.KeyFactory;
import java.security.spec.X509EncodedKeySpec;
import java.text.DateFormat;
import java.util.Date;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

import static com.hyperviper.launcher.Ui.*;

public final class MainActivity extends Activity {
    private static final String UNREACHABLE = "Updates can't be reached right now. You can still launch the build you have.";
    /** The games, in the order they're shown. The first one's files keep the places they had when it was the only one. */
    private enum Game {
        GT("HyperViper GT Server", "Gorilla Tag", "menu", "update.bin", Updater.GT, "Hold Y in the game to open it."),
        AC("HyperViper AC Server", "Animal Company", "menu-ac", "update-ac.bin", Updater.AC, "Press Y in the game to open it.");

        final String title, name, place, online, lib, open;

        Game(String title, String name, String place, String online, String lib, String open) {
            this.title = title;
            this.name = name;
            this.place = place;
            this.online = online;
            this.lib = lib;
            this.open = open;
        }
    }

    private static final Game[] GAMES = Game.values();
    private static final String[] TABS = {"Launch", "Updates", "Console", "Settings"};

    private final Handler screen = new Handler(Looper.getMainLooper());
    private final ExecutorService work = Executors.newSingleThreadExecutor();  // one job at a time
    private final ExecutorService rootWork = Executors.newSingleThreadExecutor();  // may wait for a popup
    private final Root root = new Root();
    private SharedPreferences settings;
    private File log, crash;
    private final Updater[] updaters = new Updater[GAMES.length];
    private Game game = Game.GT;  // the one Launch starts
    private String setupError;
    private volatile String onlineUrl = "";  // where published builds are; empty if this launcher was built without one

    private final View[] pages = new View[TABS.length];
    private final TextView[] tabs = new TextView[TABS.length];
    private View marker, helpCard;
    private int tab = -1;

    private Ui.LaunchButton launch;
    private Ui.Light light;
    private TextView rootText, rootHelp, step, updateText, installedText, console;
    private final View[] choices = new View[GAMES.length];
    private final TextView[] builds = new TextView[GAMES.length];
    private ProgressBar progress;
    private boolean rooted, busy, watching;
    private long launchedAt;

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        settings = getSharedPreferences("settings", MODE_PRIVATE);
        if (settings.getString("game", "").equals(Game.AC.name())) game = Game.AC;
        log = new File(getFilesDir(), "launch.log");
        crash = new File(getFilesDir(), "crash.txt");
        Thread.UncaughtExceptionHandler usual = Thread.getDefaultUncaughtExceptionHandler();
        Thread.setDefaultUncaughtExceptionHandler((t, e) -> {  // shown in the Console tab next time
            try (PrintWriter out = new PrintWriter(crash)) {
                e.printStackTrace(out);
            } catch (IOException ignored) {
                // nothing more can be done
            }
            if (usual != null) usual.uncaughtException(t, e);
        });

        setContentView(buildScreen());
        show(0);
        showInstalled();
        readConsole();
        // The app was closed while a launch was still going
        String earlier = output();
        if (!earlier.isEmpty() && !earlier.contains("\nEXIT ") && System.currentTimeMillis() - log.lastModified() < 120_000) {
            launchedAt = log.lastModified();
            watching = true;
            setBusy(true);
            screen.post(this::watchLaunch);
        }
        work.execute(() -> {
            setUp();
            screen.post(() -> {
                showInstalled();
                if (setupError == null && settings.getBoolean("checkOnOpen", true)) checkForUpdates();
            });
        });
    }

    @Override
    protected void onResume() {
        super.onResume();
        if (!rooted) checkRoot();  // coming back from the root app, for example
    }

    @Override
    protected void onDestroy() {
        screen.removeCallbacksAndMessages(null);
        work.shutdown();
        rootWork.shutdown();
        super.onDestroy();
    }

    // ---- Work, always off the main thread ----

    private File folder(Game g) {
        return new File(getFilesDir(), g.place);
    }

    /** Unpacks the menus that come inside this app, unless a newer one is already installed. */
    private void setUp() {
        try {
            onlineUrl = new String(asset("online.txt"), StandardCharsets.UTF_8).trim();
            byte[] key = asset("update-key.der");
            for (Game g : GAMES) {
                Updater u = new Updater(KeyFactory.getInstance("EC").generatePublic(new X509EncodedKeySpec(key)), folder(g), g.lib);
                Updater.Build own = new Updater.Build(new String(asset(g.place + ".txt"), StandardCharsets.UTF_8).trim());
                if (u.isNew(own)) u.install(own, asset(g.place + ".zip"));
                updaters[g.ordinal()] = u;
            }
            File injector = new File(folder(Game.GT), "frida-inject");
            long size = Long.parseLong(new String(asset("frida-size.txt"), StandardCharsets.UTF_8).trim());
            if (injector.length() != size) {
                say("Unpacking (first start only)...");
                File temp = new File(folder(Game.GT), "frida-inject.new");
                try (InputStream in = getAssets().open("frida-inject"); FileOutputStream out = new FileOutputStream(temp)) {
                    byte[] buffer = new byte[1 << 18];
                    for (int n; (n = in.read(buffer)) > 0; ) out.write(buffer, 0, n);
                }
                if (temp.length() != size || !temp.renameTo(injector)) throw new IOException("not enough space on the headset?");
                say("");
            }
            // It's big, so the other game's folder only points at it
            File other = new File(folder(Game.AC), "frida-inject");
            if (other.length() != size) {
                Files.deleteIfExists(other.toPath());
                Files.createSymbolicLink(other.toPath(), Paths.get("..", Game.GT.place, "frida-inject"));
            }
            setupError = null;
        } catch (Exception e) {
            setupError = "Couldn't unpack the menu: " + e.getMessage();
            say(setupError);
        }
    }

    /** Installs a game's newest build, published or on the home network. Returns what happened, in words. Throws if it couldn't. */
    private String update(Game g) throws Exception {
        Updater updater = updaters[g.ordinal()];
        if (updater == null) throw new IOException(setupError);
        Updater.Answer near = null, online = null;
        Exception why = null;
        String address = settings.getString("pc", "").trim();
        try {
            if (address.isEmpty()) address = Updater.find(Updater.FIND_PORT, 1000);
            else if (!address.contains(":")) address += ":" + Updater.HTTP_PORT;
            if (address != null) near = updater.ask(address, () -> say("Preparing the newest build..."));
        } catch (FileNotFoundException e) {
            // this game isn't offered there
        } catch (Exception e) {
            why = e;
        }
        if (!onlineUrl.isEmpty()) {
            try {
                online = updater.online(onlineUrl.replaceFirst("[^/]+$", g.online));
            } catch (FileNotFoundException e) {
                // nor published yet
            } catch (Exception e) {
                why = e;
            }
        }
        if (near == null && online == null) {
            if (why != null) throw why;
            return UNREACHABLE;
        }
        Updater.Answer best = near == null || near.build == null || (online != null && online.build.built > near.build.built) ? online : near;
        String result = "You have the newest build.";
        if (best != null && best.build != null && updater.isNew(best.build)) {
            say("Downloading build " + best.build.version + "...");
            updater.install(best.build, best.zip != null ? best.zip : updater.download(address, best.build));
            result = "Installed build " + best.build.version + ".";
        }
        if (near != null && !near.error.isEmpty()) result = "The newest build has an error, so the last working one is kept:\n" + near.error;
        return result;
    }

    /** The same, with a problem put into words too. */
    private String tryUpdate(Game g) {
        try {
            return update(g);
        } catch (Exception e) {
            return updateError(e);
        }
    }

    private static String updateError(Exception e) {
        if (e instanceof java.net.SocketException || e instanceof java.net.SocketTimeoutException || e instanceof java.net.UnknownHostException
                || e instanceof javax.net.ssl.SSLException)
            return UNREACHABLE;
        return "Update failed: " + e.getMessage();
    }

    private void checkForUpdates() {
        if (busy) return;
        setBusy(true);
        say("Checking for updates...");
        work.execute(() -> {
            StringBuilder all = new StringBuilder();
            String chosen = "";
            for (Game g : GAMES) {
                String result = tryUpdate(g);
                if (g == game) chosen = result;
                all.append(all.length() == 0 ? "" : "\n\n").append(g.title).append("\n").append(result);
            }
            String first = chosen.split("\n")[0];
            screen.post(() -> {
                updateText.setText(all);
                step.setText(first);
                showInstalled();
                setBusy(false);
            });
        });
    }

    private void checkRoot() {
        light.show(AMBER);
        rootText.setText("Checking for root...");
        String custom = settings.getString("su", "").trim();
        rootWork.execute(() -> {
            boolean yes = root.check(custom);
            screen.post(() -> showRoot(yes));
        });
    }

    private void launch() {
        if (busy || !rooted) return;
        setBusy(true);
        Game g = game;
        boolean restart = settings.getBoolean("restart", false), updateFirst = settings.getBoolean("updateFirst", true);
        work.execute(() -> {
            String note = "";
            if (setupError != null) setUp();
            if (setupError != null) {
                screen.post(() -> setBusy(false));
                return;
            }
            if (updateFirst) {
                say("Checking for a new build...");
                note = tryUpdate(g);
            }
            boolean started = false;
            try (FileOutputStream out = new FileOutputStream(log)) {
                out.write((g.title + "\nBuild " + updaters[g.ordinal()].installed().version + "\n" + (note.isEmpty() ? "" : note + "\n")).getBytes(StandardCharsets.UTF_8));
            } catch (IOException e) {
                say("Couldn't write the log: " + e.getMessage());
            }
            // The script writes to its own file, so the note above stays readable
            File output = new File(getFilesDir(), "script.log");
            try {
                new FileOutputStream(output).close();  // empties it
                started = root.start(new File(folder(g), "run.sh"), output, restart);
            } catch (IOException e) {
                say("Couldn't write the log: " + e.getMessage());
            }
            boolean ok = started;
            String updated = note;
            screen.post(() -> {
                showInstalled();
                if (!updated.isEmpty()) updateText.setText(g.title + "\n" + updated);
                if (!ok) {
                    step.setText("Root stopped working. Turn it on again, then press Check Again.");
                    showRoot(false);
                    setBusy(false);
                    return;
                }
                launchedAt = System.currentTimeMillis();
                watching = true;
                watchLaunch();
            });
        });
    }

    // ---- Showing what's going on ----

    private void say(String s) {
        screen.post(() -> {
            step.setText(s);
            if (!s.isEmpty()) updateText.setText(s);
        });
    }

    private String output() {
        return read(new File(getFilesDir(), "script.log"));
    }

    /** Follows the script's output until it says EXIT. */
    private void watchLaunch() {
        if (!watching) return;
        progress.setIndeterminate(false);
        String out = output();
        readConsole();
        float seconds = (System.currentTimeMillis() - launchedAt) / 1000f;
        String[] lines = out.trim().split("\n");
        String last = lines[lines.length - 1];
        boolean done = last.startsWith("EXIT ");
        if (done || seconds > 240) {
            watching = false;
            setBusy(false);
            progress.setProgress(done && last.equals("EXIT 0") ? 1000 : 0, true);
            String stop = "It stopped without saying why. See the Console tab.";
            for (String l : lines) if (l.startsWith("STOP: ")) stop = l.substring(6);
            step.setText(done && last.equals("EXIT 0") ? "HyperViper is loaded! " + game.open
                    : done ? stop : "This is taking too long. See the Console tab.");
            return;
        }
        // Roughly how far along each message is
        String[] marks = {"Stopping", "Opening", "Waiting 30", "Loading into", "Loaded. Waiting"};
        int[] from = {60, 120, 180, 640, 740}, to = {110, 170, 620, 720, 980};
        for (int i = marks.length - 1; i >= 0; i--) {
            if (!out.contains(marks[i])) continue;
            int now = Math.max(from[i], progress.getProgress());
            progress.setProgress(Math.min(to[i], now + 5), true);
            break;
        }
        if (!last.isEmpty()) step.setText(last);
        screen.postDelayed(this::watchLaunch, 400);
    }

    private void readConsole() {
        String text = read(crash);
        if (!text.isEmpty()) text = "The launcher crashed last time:\n" + text + "\n";
        text += read(log) + output();
        String shown = text.isEmpty() ? "Nothing here yet. Press Launch and the commands' output shows up here." : text;
        if (!shown.contentEquals(console.getText())) console.setText(shown);
    }

    private void setBusy(boolean on) {
        busy = on;
        progress.animate().alpha(on ? 1 : 0).setDuration(250);
        if (on) progress.setProgress(0);
        progress.setIndeterminate(on && !watching);
        launch.setReady(rooted && !on);
        for (View c : choices) c.setEnabled(!on);  // the messages belong to the game that was started
    }

    private void showRoot(boolean yes) {
        rooted = yes;
        light.show(yes ? GREEN : RED);
        rootText.setText(yes ? "Rooted! Ready To Launch" : "Not Rooted");
        helpCard.setVisibility(yes ? View.GONE : View.VISIBLE);
        launch.setReady(yes && !busy);
    }

    private void showInstalled() {
        StringBuilder all = new StringBuilder();
        for (Game g : GAMES) {
            Updater u = updaters[g.ordinal()];
            Updater.Build b = u == null ? null : u.installed();
            builds[g.ordinal()].setText(b == null ? g.name : g.name + ", build " + b.version);
            String when = b == null ? "" : DateFormat.getDateTimeInstance(DateFormat.MEDIUM, DateFormat.SHORT).format(new Date(b.built * 1000));
            all.append(all.length() == 0 ? "" : "\n\n").append(g.title).append("\n")
                    .append(b == null ? "Unpacking..." : "Build " + b.version + ", made " + when);
        }
        installedText.setText(all);
    }

    private void choose(Game g) {
        if (busy) return;
        if (g != game) step.setText("");
        game = g;
        settings.edit().putString("game", g.name()).apply();
        showChoice();
    }

    private void showChoice() {
        for (Game g : GAMES) {
            View c = choices[g.ordinal()];
            boolean on = g == game;
            GradientDrawable d = on ? box(this, 18, PURPLE, DEEP) : box(this, 18, CARD);
            d.setStroke(dp(this, on ? 2 : 1), on ? 0xFFC27BFF : LINE);
            c.setBackground(new RippleDrawable(ColorStateList.valueOf(0x40FFFFFF), d, null));
            c.setSelected(on);
            builds[g.ordinal()].setTextColor(on ? TEXT : DIM);
        }
    }

    private void show(int to) {
        if (to == tab) return;
        int from = tab;
        tab = to;
        for (int i = 0; i < TABS.length; i++) {
            tabs[i].setTextColor(i == to ? TEXT : DIM);
            View page = pages[i];
            page.animate().cancel();
            if (i == to) {
                page.setVisibility(View.VISIBLE);
                page.setAlpha(0);
                page.setTranslationY(dp(this, from < 0 ? 0 : to > from ? 36 : -36));
                page.animate().alpha(1).translationY(0).setDuration(240).setInterpolator(new DecelerateInterpolator()).withEndAction(null);
            } else if (i == from) {
                page.animate().alpha(0).setDuration(120).withEndAction(() -> page.setVisibility(View.INVISIBLE));
            } else {
                page.setVisibility(View.INVISIBLE);
            }
        }
        marker.animate().translationY(to * dp(this, 56)).setDuration(240).setInterpolator(new DecelerateInterpolator());
        if (to == 2) readConsole();
    }

    // ---- The screen ----

    private View buildScreen() {
        FrameLayout all = new FrameLayout(this);
        // Purple glow over black that fades in and out, like the menu in the game
        View glow = new View(this);
        GradientDrawable g = new GradientDrawable(GradientDrawable.Orientation.TL_BR, new int[] {0xFF6A1BB8, 0xFF220A3D, 0xFF000000});
        glow.setBackground(g);
        all.addView(glow, new FrameLayout.LayoutParams(FILL, FILL));
        ObjectAnimator fade = ObjectAnimator.ofFloat(glow, "alpha", 0.75f, 0.2f).setDuration(3200);
        fade.setRepeatCount(ValueAnimator.INFINITE);
        fade.setRepeatMode(ValueAnimator.REVERSE);
        fade.start();

        LinearLayout split = new LinearLayout(this);
        all.addView(split, new FrameLayout.LayoutParams(FILL, FILL));
        split.addView(buildTabs(), new LinearLayout.LayoutParams(dp(this, 212), FILL));
        FrameLayout content = new FrameLayout(this);
        split.addView(content, new LinearLayout.LayoutParams(0, FILL, 1));
        LinearLayout[] bodies = {launchPage(), updatesPage(), consolePage(), settingsPage()};
        for (int i = 0; i < bodies.length; i++) {
            bodies[i].setPadding(dp(this, 28), dp(this, 28), dp(this, 28), dp(this, 28));
            ScrollView scroll = new ScrollView(this);
            scroll.setFillViewport(true);
            scroll.setVerticalScrollBarEnabled(false);
            scroll.addView(bodies[i]);
            pages[i] = scroll;
            content.addView(scroll, new FrameLayout.LayoutParams(FILL, FILL));
        }
        return all;
    }

    private View buildTabs() {
        LinearLayout side = column(this);
        side.setBackgroundColor(0x66000000);
        side.setPadding(dp(this, 14), dp(this, 28), dp(this, 14), dp(this, 20));
        TextView name = text(this, "HyperViper", 24, TEXT, true);
        name.setPadding(dp(this, 12), 0, 0, 0);
        side.addView(name);
        TextView sub = text(this, "Launcher", 14, DIM, false);
        sub.setPadding(dp(this, 12), 0, 0, 0);
        side.addView(sub);

        FrameLayout stack = new FrameLayout(this);
        marker = new View(this);
        marker.setBackground(box(this, 14, PURPLE, DEEP));
        stack.addView(marker, new FrameLayout.LayoutParams(FILL, dp(this, 48)));
        for (int i = 0; i < TABS.length; i++) {
            int index = i;
            TextView t = text(this, TABS[i], 17, DIM, true);
            t.setGravity(Gravity.CENTER_VERTICAL);
            t.setPadding(dp(this, 18), 0, 0, 0);
            t.setOnClickListener(v -> show(index));
            springy(t);
            FrameLayout.LayoutParams p = new FrameLayout.LayoutParams(FILL, dp(this, 48));
            p.topMargin = i * dp(this, 56);
            stack.addView(t, p);
            tabs[i] = t;
        }
        side.addView(stack, size(this, FILL, WRAP, 26));
        return side;
    }

    private LinearLayout launchPage() {
        LinearLayout page = column(this);
        page.setGravity(Gravity.CENTER_VERTICAL);
        LinearLayout games = row(this);
        games.setClipChildren(false);
        for (Game g : GAMES) {
            LinearLayout c = column(this);
            c.setPadding(dp(this, 20), dp(this, 18), dp(this, 20), dp(this, 18));
            c.addView(text(this, g.title, 21, TEXT, true));
            builds[g.ordinal()] = text(this, "", 14, DIM, false);
            c.addView(builds[g.ordinal()], size(this, FILL, WRAP, 2));
            c.setOnClickListener(v -> choose(g));
            springy(c);
            choices[g.ordinal()] = c;
            LinearLayout.LayoutParams each = new LinearLayout.LayoutParams(0, WRAP, 1);
            if (g.ordinal() > 0) each.leftMargin = dp(this, 14);
            games.addView(c, each);
        }
        showChoice();
        page.addView(games);

        LinearLayout row = row(this);
        launch = new Ui.LaunchButton(this);
        launch.setOnClickListener(v -> launch());
        row.addView(launch, new LinearLayout.LayoutParams(dp(this, 270), dp(this, 96)));
        light = new Ui.Light(this);
        LinearLayout.LayoutParams p = new LinearLayout.LayoutParams(dp(this, 34), dp(this, 34));
        p.leftMargin = dp(this, 20);
        row.addView(light, p);
        rootText = text(this, "", 19, TEXT, true);
        rootText.setPadding(dp(this, 8), 0, 0, 0);
        row.addView(rootText, new LinearLayout.LayoutParams(0, WRAP, 1));
        row.setClipToPadding(false);
        row.setClipChildren(false);
        page.setClipChildren(false);
        page.addView(row, size(this, FILL, WRAP, 28));

        progress = new ProgressBar(this, null, android.R.attr.progressBarStyleHorizontal);
        progress.setMax(1000);
        progress.setAlpha(0);
        progress.setProgressTintList(ColorStateList.valueOf(0xFFB046FF));
        progress.setIndeterminateTintList(ColorStateList.valueOf(0xFFB046FF));
        page.addView(progress, size(this, FILL, dp(this, 14), 22));
        step = text(this, "", 16, DIM, false);
        page.addView(step, size(this, FILL, WRAP, 6));

        LinearLayout help = card(this);
        rootHelp = text(this, "The menu needs root to get into the game. Turn root on, allow HyperViper Launcher if a popup asks, then check again.", 15, DIM, false);
        helpCard = help;
        help.addView(rootHelp);
        help.addView(button(this, "Check Again", () -> {
            if (!busy) checkRoot();
        }), size(this, WRAP, WRAP, 12));
        page.addView(help, size(this, FILL, WRAP, 22));
        return page;
    }

    private LinearLayout updatesPage() {
        LinearLayout page = column(this);
        page.addView(text(this, "Updates", 28, TEXT, true));
        LinearLayout have = card(this);
        have.addView(text(this, "Installed", 14, DIM, true));
        installedText = text(this, "", 18, TEXT, false);
        have.addView(installedText, size(this, FILL, WRAP, 4));
        page.addView(have, size(this, FILL, WRAP, 18));
        LinearLayout get = card(this);
        get.addView(text(this, "Newest", 14, DIM, true));
        updateText = text(this, "Check to see if there's a newer build.", 16, TEXT, false);
        get.addView(updateText, size(this, FILL, WRAP, 4));
        get.addView(button(this, "Check For Updates", this::checkForUpdates), size(this, WRAP, WRAP, 14));
        page.addView(get, size(this, FILL, WRAP, 14));
        TextView how = text(this, "Every update is checked before it's installed, and anything that isn't a real HyperViper build is blocked.", 14, DIM, false);
        page.addView(how, size(this, FILL, WRAP, 16));
        return page;
    }

    private LinearLayout consolePage() {
        LinearLayout page = column(this);
        LinearLayout top = row(this);
        top.addView(text(this, "Console", 28, TEXT, true), new LinearLayout.LayoutParams(0, WRAP, 1));
        top.addView(button(this, "Copy", () -> ((ClipboardManager) getSystemService(CLIPBOARD_SERVICE))
                .setPrimaryClip(ClipData.newPlainText("HyperViper", console.getText()))));
        page.addView(top);
        LinearLayout box = card(this);
        console = text(this, "", 13, TEXT, false);
        console.setTypeface(Typeface.MONOSPACE);
        console.setTextIsSelectable(true);
        box.addView(console);
        page.addView(box, size(this, FILL, WRAP, 18));
        return page;
    }

    private LinearLayout settingsPage() {
        LinearLayout page = column(this);
        page.addView(text(this, "Settings", 28, TEXT, true));
        LinearLayout card = card(this);
        toggle(card, "checkOnOpen", true, "Check for updates when opened", "Gets the newest build as soon as the launcher starts.");
        toggle(card, "updateFirst", true, "Update before every launch", "Makes sure you always play with the newest build.");
        toggle(card, "restart", false, "Always restart the game", "Also stops any other menu that's loaded. Otherwise it only restarts when it has to.");
        page.addView(card, size(this, FILL, WRAP, 18));

        LinearLayout more = card(this);
        field(more, "pc", "Update address", "Found automatically");
        field(more, "su", "Root command", "Found automatically");
        page.addView(more, size(this, FILL, WRAP, 14));

        LinearLayout about = card(this);
        about.addView(text(this, "About", 17, TEXT, true));
        about.addView(text(this, "The Gorilla Tag menu is based on ii's Stupid Menu by Goldentrophy Software. The Animal Company menu is drawn with Dear ImGui. Free software under the GPL-3.0 license; "
                + "every update includes its source code. Uses Frida to load the menus.\n\nGorilla Tag mods work in private and modded lobbies, and when you're not in a lobby. "
                + "Animal Company mods work while you're alone in a modded server. "
                + "Modding can get your account banned.", 14, DIM, false), size(this, FILL, WRAP, 4));
        page.addView(about, size(this, FILL, WRAP, 14));
        return page;
    }

    private void toggle(LinearLayout into, String id, boolean usual, String title, String info) {
        LinearLayout row = row(this);
        LinearLayout words = column(this);
        words.addView(text(this, title, 17, TEXT, true));
        words.addView(text(this, info, 14, DIM, false));
        row.addView(words, new LinearLayout.LayoutParams(0, WRAP, 1));
        Switch s = new Switch(this);
        int[][] states = {{android.R.attr.state_checked}, {}};
        s.setThumbTintList(new ColorStateList(states, new int[] {0xFFC27BFF, 0xFF8E7BA8}));
        s.setTrackTintList(new ColorStateList(states, new int[] {PURPLE, 0xFF4A3766}));
        s.setChecked(settings.getBoolean(id, usual));
        s.setContentDescription(title);
        s.setOnCheckedChangeListener((v, on) -> settings.edit().putBoolean(id, on).apply());
        row.addView(s);
        row.setOnClickListener(v -> s.toggle());
        into.addView(row, size(this, FILL, WRAP, into.getChildCount() == 0 ? 0 : 16));
    }

    private void field(LinearLayout into, String id, String title, String hint) {
        into.addView(text(this, title, 15, TEXT, true), size(this, FILL, WRAP, into.getChildCount() == 0 ? 0 : 16));
        EditText e = input(this, hint, settings.getString(id, ""));
        e.addTextChangedListener(new TextWatcher() {
            @Override public void beforeTextChanged(CharSequence s, int a, int b, int c) {}
            @Override public void onTextChanged(CharSequence s, int a, int b, int c) {}
            @Override public void afterTextChanged(Editable s) {
                settings.edit().putString(id, s.toString()).apply();
            }
        });
        into.addView(e, size(this, FILL, WRAP, 6));
    }

    // ---- Files ----

    private byte[] asset(String name) throws IOException {
        try (InputStream in = getAssets().open(name)) {
            return Updater.readAll(in, 64 << 20);
        }
    }

    private static String read(File f) {
        try {
            byte[] all = Files.readAllBytes(f.toPath());
            int from = Math.max(0, all.length - 60_000);
            return new String(all, from, all.length - from, StandardCharsets.UTF_8);
        } catch (IOException e) {
            return "";
        }
    }
}
