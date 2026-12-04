package org.primu;

import org.libsdl.app.SDLActivity;

public class PrimUActivity extends SDLActivity {
    @Override
    protected String[] getLibraries() {
        return new String[] { "SDL2", "main" };
    }
}
