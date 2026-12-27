// Copyright (C) 2026 the Replumbed authors. GPL-3.0-or-later.
package io.github.gminustwo.replumbed;

import android.app.Activity;
import android.content.Intent;
import android.os.Bundle;

/** In a process of its own: ends the app's, and starts {@link ReplumbedActivity} again with the arguments it was given. */
public class RelaunchActivity extends Activity {
    static final String PID = "io.github.gminustwo.replumbed.PID";

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        final int pid = getIntent().getIntExtra(PID, -1);
        if (pid > 0) android.os.Process.killProcess(pid);
        final Intent next = new Intent(this, ReplumbedActivity.class);
        next.putExtra(ReplumbedActivity.ARGS, getIntent().getStringArrayExtra(ReplumbedActivity.ARGS));
        next.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_CLEAR_TASK);
        startActivity(next);
        finish();
        Runtime.getRuntime().exit(0);
    }
}
