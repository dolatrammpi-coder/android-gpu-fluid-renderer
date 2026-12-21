package com.shivakashyap.prismrender

import android.content.Context
import android.text.InputType
import android.view.View
import android.widget.*

/** Numeric controls work on a model's additive transform layer. */
class SceneEditorPanel(context: Context, private val session: SceneEditorSession,
    private val changed: () -> Unit, private val selection: (Int) -> Unit,
    private val save: () -> Unit, private val done: () -> Unit,
    private val previewSeconds: Double, private val seek: (Double) -> Unit) : LinearLayout(context) {
    private val objects=Spinner(context)
    private val details=TextView(context)
    private val values=Array(9) { EditText(context).apply {
        inputType=InputType.TYPE_CLASS_NUMBER or InputType.TYPE_NUMBER_FLAG_DECIMAL or InputType.TYPE_NUMBER_FLAG_SIGNED
        setSingleLine(true);textSize=13f
    } }
    private lateinit var visibilityButton: Button
    private lateinit var undoButton: Button
    private lateinit var redoButton: Button
    private var updating=false

    init {
        orientation=VERTICAL
        addView(TextView(context).apply { text="Model editor • offsets from imported transform";textSize=14f })
        val body=LinearLayout(context).apply { orientation=VERTICAL }
        body.addView(objects);body.addView(details)
        listOf("Position offset (m)","Rotation offset (degrees)","Scale multiplier").forEachIndexed { row,label ->
            body.addView(TextView(context).apply { text=label })
            body.addView(LinearLayout(context).apply {
                for(axis in 0..2)addView(values[row*3+axis].apply {
                    hint=listOf("X","Y","Z")[axis]
                    contentDescription="$label ${listOf("X","Y","Z")[axis]}"
                },LayoutParams(0,LayoutParams.WRAP_CONTENT,1f))
            })
        }
        fun action(text: String, block: () -> Unit) = Button(context).apply {
            this.text=text
            setOnClickListener {
                try { block() } catch(error: Exception) {
                    Toast.makeText(context,error.message ?: "Editor action failed",Toast.LENGTH_LONG).show()
                }
            }
        }
        val time=EditText(context).apply {
            inputType=InputType.TYPE_CLASS_NUMBER or InputType.TYPE_NUMBER_FLAG_DECIMAL
            setSingleLine(true);setText(previewSeconds.toString())
            contentDescription="Preview time in seconds"
        }
        body.addView(TextView(context).apply {text="Preview time (seconds)"})
        body.addView(LinearLayout(context).apply {
            addView(time,LayoutParams(0,LayoutParams.WRAP_CONTENT,1f))
            addView(action("Go") {seek(time.text.toString().toDoubleOrNull() ?: error("Enter preview seconds"))})
        })
        body.addView(action("Apply transform") {
            val parsed=values.map { it.text.toString().trim().toDoubleOrNull() ?: error("Enter finite X, Y and Z numbers") }
            session.apply(parsed.subList(0,3),parsed.subList(3,6),parsed.subList(6,9))
            changed();refresh()
        })
        body.addView(LinearLayout(context).apply {
            visibilityButton=action("Hide") { session.toggleVisibility();changed();refresh() }
            addView(visibilityButton,LayoutParams(0,LayoutParams.WRAP_CONTENT,1f))
            addView(action("Duplicate") { session.duplicate();changed();refresh() },LayoutParams(0,LayoutParams.WRAP_CONTENT,1f))
        })
        body.addView(LinearLayout(context).apply {
            undoButton=action("Undo") { session.undo();changed();refresh() }
            redoButton=action("Redo") { session.redo();changed();refresh() }
            addView(undoButton,LayoutParams(0,LayoutParams.WRAP_CONTENT,1f))
            addView(redoButton,LayoutParams(0,LayoutParams.WRAP_CONTENT,1f))
        })
        body.addView(action("Discard this editing session") { session.discardSession();changed();refresh() })
        addView(ScrollView(context).apply { addView(body) },LayoutParams(LayoutParams.MATCH_PARENT,(260*resources.displayMetrics.density).toInt()))
        addView(LinearLayout(context).apply {
            addView(action("Save Copy",save),LayoutParams(0,LayoutParams.WRAP_CONTENT,1f))
            addView(action("Done",done),LayoutParams(0,LayoutParams.WRAP_CONTENT,1f))
        })
        objects.onItemSelectedListener=object: AdapterView.OnItemSelectedListener {
            override fun onNothingSelected(parent: AdapterView<*>?) {}
            override fun onItemSelected(parent: AdapterView<*>?,view: View?,position: Int,id: Long) {
                if(!updating) {session.selected=position;showEntry()}
            }
        }
        refresh()
    }
    fun refresh() {
        updating=true
        objects.adapter=ArrayAdapter(context,android.R.layout.simple_spinner_dropdown_item,session.entries.indices.map {session.label(it)})
        objects.setSelection(session.selected)
        updating=false
        showEntry()
    }
    private fun showEntry() {
        val e=session.entries[session.selected]
        details.text=session.sources[e.sourceIndex].path+"\nWhole model including its animation/camera. World-space effects are separate."
        (e.position+e.rotation+e.scale).forEachIndexed { i,n -> values[i].setText(n.toString()) }
        visibilityButton.text=if(e.visible) "Hide" else "Show"
        undoButton.isEnabled=session.canUndo;redoButton.isEnabled=session.canRedo
        selection(session.selected)
    }
}
