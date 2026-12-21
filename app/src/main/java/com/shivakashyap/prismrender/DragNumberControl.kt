package com.shivakashyap.prismrender

import android.content.Context
import android.text.Editable
import android.text.TextWatcher
import android.widget.*
import java.util.Locale

/** Sliders change draft fields only. Apply commits all fields as one undo step. */
class DragNumberControl(context: Context, private val field: EditText,
    private val spec: EditorSliderRange.Spec,private val changed: ()->Unit = {}) : LinearLayout(context) {
    private val slider=SeekBar(context).apply {max=1000;minimumHeight=(48*resources.displayMetrics.density).toInt()}
    private val rangeText=TextView(context).apply {textSize=10f}
    private var window: EditorSliderRange?=null
    private var dragging=false
    private var writing=false
    init {
        orientation=VERTICAL
        addView(field);addView(slider,LayoutParams(LayoutParams.MATCH_PARENT,LayoutParams.WRAP_CONTENT));addView(rangeText)
        slider.contentDescription=(field.contentDescription ?: "Value").toString()+" drag slider"
        slider.setOnSeekBarChangeListener(object: SeekBar.OnSeekBarChangeListener {
            override fun onStartTrackingTouch(bar: SeekBar) {dragging=true}
            override fun onProgressChanged(bar: SeekBar, progress: Int, fromUser: Boolean) {
                if(!fromUser)return
                val current=window ?: return
                writing=true
                try {field.setText(String.format(Locale.ROOT,"%.3f",spec.quantize(current.value(progress))))}
                finally {writing=false}
                changed()
            }
            override fun onStopTrackingTouch(bar: SeekBar) {dragging=false;sync()}
        })
        field.addTextChangedListener(object: TextWatcher {
            override fun beforeTextChanged(s: CharSequence?,start: Int,count: Int,after: Int) {}
            override fun onTextChanged(s: CharSequence?,start: Int,before: Int,count: Int) {}
            override fun afterTextChanged(s: Editable?) {if(!writing && !dragging)sync()}
        })
        sync()
    }
    private fun sync() {
        val value=field.text.toString().trim().toDoubleOrNull()
        window=try {if(value==null)null else spec.around(value)}catch(error: IllegalArgumentException){null}
        val range=window
        slider.isEnabled=range!=null
        if(range!=null) {
            slider.progress=range.progress(value!!)
            rangeText.text=String.format(Locale.ROOT,"%.3f … %.3f",range.minimum,range.maximum)
        } else rangeText.text="पहले सही number भरें"
    }
}
