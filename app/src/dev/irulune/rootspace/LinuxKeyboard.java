// SPDX-License-Identifier: GPL-3.0-or-later

package dev.irulune.rootspace;

import android.content.Context;
import android.text.InputType;
import android.view.KeyEvent;
import android.view.View;
import android.view.inputmethod.BaseInputConnection;
import android.view.inputmethod.EditorInfo;
import android.view.inputmethod.InputConnection;
import android.view.inputmethod.InputMethodManager;

/** Invisible text target for the Android keyboard: what it types goes to the guest as keys. */
final class LinuxKeyboard extends View {
    /** Vendor usage page whose usage is a Unicode code point (rootspace-linux-bridge.c). */
    static final int PAGE_UNICODE = 0xFF10;
    private static final int SHIFT = 0x100, HID_SHIFT = 0xE1;
    private static final int HID_ENTER = 0x28, HID_BACKSPACE = 0x2A, HID_TAB = 0x2B, HID_DELETE = 0x4C;

    interface Sink {
        /** One press and release, with any modifiers the toolbar holds. */
        void tap(int page, int usage, boolean shift);
    }

    private final Sink sink;

    LinuxKeyboard(Context c, Sink sink) {
        super(c);
        this.sink = sink;
        setFocusable(true);
        setFocusableInTouchMode(true);
    }

    void show() {
        requestFocus();
        InputMethodManager imm = getContext().getSystemService(InputMethodManager.class);
        imm.showSoftInput(this, 0);
    }

    void hide() {
        InputMethodManager imm = getContext().getSystemService(InputMethodManager.class);
        imm.hideSoftInputFromWindow(getWindowToken(), 0);
    }

    @Override public boolean onCheckIsTextEditor() {
        return true;
    }

    @Override public InputConnection onCreateInputConnection(EditorInfo out) {
        // A visible password makes keyboards commit each letter, with no suggestions.
        out.inputType = InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_VARIATION_VISIBLE_PASSWORD
                | InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS;
        out.imeOptions = EditorInfo.IME_FLAG_NO_EXTRACT_UI | EditorInfo.IME_FLAG_NO_FULLSCREEN
                | EditorInfo.IME_ACTION_NONE;
        return new BaseInputConnection(this, false) {
            private String composing = "";

            /** Replaces the text still being composed, as typed so far, with the new one. */
            private void replace(CharSequence text) {
                String next = text.toString();
                int same = 0;
                while (same < composing.length() && same < next.length()
                        && composing.charAt(same) == next.charAt(same)) same++;
                if (same > 0 && Character.isHighSurrogate(next.charAt(same - 1))) same--;
                for (int i = composing.codePointCount(same, composing.length()); i > 0; i--) key(HID_BACKSPACE);
                type(next.substring(same));
                composing = next;
            }

            @Override public boolean commitText(CharSequence text, int cursor) {
                replace(text);
                composing = "";
                return true;
            }

            @Override public boolean setComposingText(CharSequence text, int cursor) {
                replace(text);
                return true;
            }

            @Override public boolean finishComposingText() {
                composing = "";
                return true;
            }

            @Override public boolean deleteSurroundingText(int before, int after) {
                for (int i = 0; i < Math.min(before, 1000); i++) key(HID_BACKSPACE);
                for (int i = 0; i < Math.min(after, 1000); i++) key(HID_DELETE);
                return true;
            }

            @Override public boolean sendKeyEvent(KeyEvent e) {
                if (e.getAction() != KeyEvent.ACTION_DOWN) return true;
                int code = e.getKeyCode();
                if (code == KeyEvent.KEYCODE_DEL) key(HID_BACKSPACE);
                else if (code == KeyEvent.KEYCODE_FORWARD_DEL) key(HID_DELETE);
                else if (code == KeyEvent.KEYCODE_ENTER) key(HID_ENTER);
                else if (code == KeyEvent.KEYCODE_TAB) key(HID_TAB);
                else if (e.getUnicodeChar() != 0) type(new String(Character.toChars(e.getUnicodeChar())));
                return true;
            }

            @Override public boolean performEditorAction(int action) {
                key(HID_ENTER);
                return true;
            }
        };
    }

    private void key(int usage) {
        sink.tap(PanelLink.PAGE_KEYBOARD, usage, false);
    }

    private void type(String text) {
        for (int i = 0; i < text.length(); ) {
            int cp = text.codePointAt(i);
            i += Character.charCount(cp);
            int hid = usage(cp);
            if (hid != 0) sink.tap(PanelLink.PAGE_KEYBOARD, hid & 0xFF, (hid & SHIFT) != 0);
            else if (cp >= 0x80) sink.tap(PAGE_UNICODE, cp, false);
        }
    }

    /** US-layout HID usage for an ASCII character, with SHIFT where needed; 0 if none. */
    static int usage(int c) {
        if (c >= 'a' && c <= 'z') return 0x04 + c - 'a';
        if (c >= 'A' && c <= 'Z') return SHIFT | (0x04 + c - 'A');
        if (c >= '1' && c <= '9') return 0x1E + c - '1';
        if (c == '0') return 0x27;
        if (c == '\n') return HID_ENTER;
        if (c == '\t') return HID_TAB;
        if (c == ' ') return 0x2C;
        int i = "!@#$%^&*()".indexOf(c);
        if (i >= 0) return SHIFT | (0x1E + i);
        i = "-=[]\\".indexOf(c);
        if (i >= 0) return 0x2D + i;
        i = "_+{}|".indexOf(c);
        if (i >= 0) return SHIFT | (0x2D + i);
        i = ";'`,./".indexOf(c);
        if (i >= 0) return 0x33 + i;
        i = ":\"~<>?".indexOf(c);
        return i >= 0 ? SHIFT | (0x33 + i) : 0;
    }
}
