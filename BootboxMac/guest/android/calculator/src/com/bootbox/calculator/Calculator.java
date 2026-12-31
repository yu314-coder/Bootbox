package com.bootbox.calculator;

import android.app.Activity;
import android.os.Bundle;
import android.view.Gravity;
import android.view.KeyEvent;
import android.view.View;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.TextView;
import java.math.BigDecimal;
import java.math.MathContext;
import java.math.RoundingMode;

/** A plain calculator: + - × ÷ %, brackets, decimals with 30 digits; works from the keyboard too. */
public class Calculator extends Activity {
    private static final String[][] KEYS = {{"C", "(", ")", "⌫"}, {"7", "8", "9", "÷"}, {"4", "5", "6", "×"}, {"1", "2", "3", "−"}, {"0", ".", "%", "+"}, {"="}};
    private static final MathContext MC = new MathContext(30, RoundingMode.HALF_EVEN);
    private TextView line, result;
    private String text = "";

    @Override public void onCreate(Bundle state) {
        super.onCreate(state);
        if (getActionBar() != null) getActionBar().hide();
        if (state != null) text = state.getString("text", "");
        LinearLayout root = new LinearLayout(this); root.setOrientation(LinearLayout.VERTICAL); root.setPadding(24, 24, 24, 24);
        line = display(34); result = display(24); result.setAlpha(0.6f);
        root.addView(line, row(2)); root.addView(result, row(1));
        for (String[] keys : KEYS) {
            LinearLayout r = new LinearLayout(this);
            for (final String k : keys) {
                Button b = new Button(this); b.setText(k); b.setTextSize(22); b.setAllCaps(false); b.setFocusable(false);
                b.setOnClickListener(new View.OnClickListener() { @Override public void onClick(View v) { press(k); } });
                r.addView(b, new LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.MATCH_PARENT, 1));
            }
            root.addView(r, row(1));
        }
        setContentView(root); show();
    }
    @Override protected void onSaveInstanceState(Bundle s) { super.onSaveInstanceState(s); s.putString("text", text); }

    private TextView display(int size) {
        TextView t = new TextView(this); t.setTextSize(size); t.setGravity(Gravity.END | Gravity.CENTER_VERTICAL); t.setTextIsSelectable(false); return t;
    }
    private static LinearLayout.LayoutParams row(int weight) { return new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, 0, weight); }

    private void press(String k) {
        switch (k) {
            case "C": text = ""; break;
            case "⌫": if (!text.isEmpty()) text = text.substring(0, text.length() - 1); break;
            case "=": try { text = format(new Parser(text).all()); } catch (RuntimeException e) { result.setText(text.isEmpty() ? "" : "Error"); return; } break;
            default: text += k;
        }
        show();
    }
    private void show() {
        line.setText(text);
        try { result.setText(text.matches("-?[0-9.]*") ? "" : format(new Parser(text).all())); } catch (RuntimeException e) { result.setText(""); }
    }
    static String format(BigDecimal v) {
        v = v.round(new MathContext(15, RoundingMode.HALF_EVEN)).stripTrailingZeros();
        if (v.signum() == 0) return "0";
        int digits = v.precision() - v.scale();
        return digits > 15 || digits < -8 ? v.toString() : v.toPlainString();
    }

    @Override public boolean onKeyDown(int code, KeyEvent e) {
        if (code == KeyEvent.KEYCODE_DEL) { press("⌫"); return true; }
        if (code == KeyEvent.KEYCODE_ENTER || code == KeyEvent.KEYCODE_NUMPAD_ENTER) { press("="); return true; }
        char c = (char) e.getUnicodeChar();
        String k = c == '*' ? "×" : c == '/' ? "÷" : c == '-' ? "−" : String.valueOf(c);
        if (c != 0 && "0123456789.()%+−×÷=".contains(k)) { press(k); return true; }
        return super.onKeyDown(code, e);
    }

    /** sum = product (+|− product)*; product = factor (×|÷ factor)*; factor = −factor | (sum) | number, then % */
    static final class Parser {
        private final String s; private int i;
        Parser(String text) { s = text.replace('-', '−'); }
        BigDecimal all() { BigDecimal v = sum(); if (i < s.length()) throw new NumberFormatException(); return v; }
        private boolean eat(char c) { if (i < s.length() && s.charAt(i) == c) { i++; return true; } return false; }
        private BigDecimal sum() {
            BigDecimal v = product();
            while (true) { if (eat('+')) v = v.add(product(), MC); else if (eat('−')) v = v.subtract(product(), MC); else return v; }
        }
        private BigDecimal product() {
            BigDecimal v = factor();
            while (true) {
                if (eat('×')) v = v.multiply(factor(), MC); else if (eat('÷')) v = v.divide(factor(), MC);
                else if (i < s.length() && s.charAt(i) == '(') v = v.multiply(factor(), MC); else return v;
            }
        }
        private BigDecimal factor() {
            BigDecimal v;
            if (eat('−')) return factor().negate();
            if (eat('(')) { v = sum(); if (!eat(')') && i < s.length()) throw new NumberFormatException(); }
            else {
                int from = i;
                while (i < s.length() && (Character.isDigit(s.charAt(i)) || s.charAt(i) == '.' || s.charAt(i) == 'E'
                        || i > from && s.charAt(i - 1) == 'E' && "+−".indexOf(s.charAt(i)) >= 0)) i++;
                v = new BigDecimal(s.substring(from, i).replace('−', '-'));
            }
            while (eat('%')) v = v.divide(BigDecimal.valueOf(100), MC);
            return v;
        }
    }
}
