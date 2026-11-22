#include "lab_view.h"
#include "window.h"
#include "theme.h"
#include "input.h"
#include <webkit2/webkit2.h>
#include <string.h>

static const char s_page[] =
#include "../shared/lab_page.inc"
;
static WebKitWebView *s_view;
static gboolean s_loaded;
typedef struct { WebKitWebView *view; int id; } PasteRequest;
static void clipboard_text(GtkClipboard *clipboard,const gchar *text,gpointer data) {
    (void)clipboard;
    PasteRequest *request=data;
    if(s_view==request->view&&!strcmp(overlay_get_current_app(),"lab")&&overlay_is_visible()) {
        gboolean ok=text&&strlen(text)<=1024*1024;
        JSCContext *context=jsc_context_new();
        JSCValue *value=jsc_value_new_string(context,ok?text:"");
        char *json=jsc_value_to_json(value,0);
        char *js=g_strdup_printf("window.Lab&&window.Lab.pasteResult(%d,%s,%s)",request->id,ok?"true":"false",json);
        webkit_web_view_evaluate_javascript(s_view,js,-1,NULL,NULL,NULL,NULL,NULL);
        g_free(js);g_free(json);g_object_unref(value);g_object_unref(context);
    }
    g_object_unref(request->view);g_free(request);
}

static void evaluate(const char *js) {
    if(s_view) webkit_web_view_evaluate_javascript(s_view,js,-1,NULL,NULL,NULL,NULL,NULL);
}
void lab_view_apply_theme(void) {
    evaluate(theme_is_light_text_on_dark()?"window.Lab&&window.Lab.theme(false)":"window.Lab&&window.Lab.theme(true)");
}
static void message(WebKitUserContentManager *manager, WebKitJavascriptResult *result, gpointer user_data) {
    (void)manager;(void)user_data;
    if(strcmp(overlay_get_current_app(),"lab"))return;
    JSCValue *value=webkit_javascript_result_get_js_value(result);
    if(!jsc_value_is_object(value))return;
    JSCValue *kind=jsc_value_object_get_property(value,"type");
    char *type=jsc_value_to_string(kind);g_object_unref(kind);
    if(!strcmp(type,"copy")) {
        JSCValue *content=jsc_value_object_get_property(value,"text");
        JSCValue *request=jsc_value_object_get_property(value,"requestId");
        int id=jsc_value_to_int32(request);g_object_unref(request);
        gboolean ok=jsc_value_is_string(content);
        char *text=ok?jsc_value_to_string(content):NULL;
        ok=ok&&text&&strlen(text)<=1024*1024;
        if(ok)gtk_clipboard_set_text(gtk_clipboard_get(GDK_SELECTION_CLIPBOARD),text,-1);
        char *ack=g_strdup_printf("window.Lab&&window.Lab.copyResult(%d,%s)",id,ok?"true":"false");
        evaluate(ack);g_free(ack);g_free(text);g_object_unref(content);
    } else if(!strcmp(type,"paste")) {
        JSCValue *id=jsc_value_object_get_property(value,"requestId");
        if(jsc_value_is_number(id)&&overlay_is_visible()) {
            PasteRequest *request=g_new0(PasteRequest,1);
            request->view=g_object_ref(s_view);request->id=jsc_value_to_int32(id);
            gtk_clipboard_request_text(gtk_clipboard_get(GDK_SELECTION_CLIPBOARD),clipboard_text,request);
        }
        g_object_unref(id);
    } else if(!strcmp(type,"search-typing")) {
        JSCValue *active=jsc_value_object_get_property(value,"active");
        input_set_lab_search_typing(jsc_value_is_boolean(active)&&jsc_value_to_boolean(active));
        g_object_unref(active);
    } else if(!strcmp(type,"home"))overlay_go_home();
    else if(!strcmp(type,"ready"))lab_view_apply_theme();
    g_free(type);
}
static gboolean policy(WebKitWebView *view,WebKitPolicyDecision *decision,WebKitPolicyDecisionType type,gpointer data) {
    (void)view;(void)data;
    if(type==WEBKIT_POLICY_DECISION_TYPE_NAVIGATION_ACTION||type==WEBKIT_POLICY_DECISION_TYPE_NEW_WINDOW_ACTION) {
        WebKitNavigationAction *action=webkit_navigation_policy_decision_get_navigation_action(WEBKIT_NAVIGATION_POLICY_DECISION(decision));
        const char *uri=webkit_uri_request_get_uri(webkit_navigation_action_get_request(action));
        if(type==WEBKIT_POLICY_DECISION_TYPE_NEW_WINDOW_ACTION||!uri||strcmp(uri,"https://cronq.lab/")!=0) {
            webkit_policy_decision_ignore(decision);return TRUE;
        }
    }
    return FALSE;
}
static void loaded(WebKitWebView *view,WebKitLoadEvent event,gpointer data) {
    (void)view;(void)data;
    if(event==WEBKIT_LOAD_FINISHED)lab_view_apply_theme();
}
static gboolean click(GtkWidget *widget,GdkEventButton *event,gpointer data) {
    (void)widget;(void)data;input_notify_native_click(event);return FALSE;
}
static void destroyed(GtkWidget *widget,gpointer data) {
    (void)widget;(void)data;s_view=NULL;s_loaded=FALSE;
}
GtkWidget *lab_view_get_widget(void) {
    if(s_view)return GTK_WIDGET(s_view);
    WebKitWebContext *context=webkit_web_context_new_ephemeral();
    WebKitUserContentManager *manager=webkit_user_content_manager_new();
    g_signal_connect(manager,"script-message-received::lab",G_CALLBACK(message),NULL);
    webkit_user_content_manager_register_script_message_handler(manager,"lab");
    s_view=WEBKIT_WEB_VIEW(g_object_new(WEBKIT_TYPE_WEB_VIEW,"web-context",context,"user-content-manager",manager,NULL));
    g_object_unref(context);g_object_unref(manager);
    gtk_style_context_add_class(gtk_widget_get_style_context(GTK_WIDGET(s_view)),"lab-view");
    webkit_settings_set_enable_developer_extras(webkit_web_view_get_settings(s_view),FALSE);
    g_signal_connect(s_view,"decide-policy",G_CALLBACK(policy),NULL);
    g_signal_connect(s_view,"load-changed",G_CALLBACK(loaded),NULL);
    g_signal_connect(s_view,"button-press-event",G_CALLBACK(click),NULL);
    g_signal_connect(s_view,"destroy",G_CALLBACK(destroyed),NULL);
    return GTK_WIDGET(s_view);
}
void lab_view_open(void) {
    if(!s_view)return;
    if(!s_loaded){s_loaded=TRUE;webkit_web_view_load_html(s_view,s_page,"https://cronq.lab/");}
    lab_view_apply_theme();
}
void lab_view_back(void) {evaluate("window.Lab&&window.Lab.back()");}

void lab_view_clipboard_action(const char *command) {
    if(!strcmp(command,"paste"))evaluate("window.Lab&&window.Lab.clipboard('paste')");
    else if(!strcmp(command,"copy"))evaluate("window.Lab&&window.Lab.clipboard('copy')");
    else if(!strcmp(command,"cut"))evaluate("window.Lab&&window.Lab.clipboard('cut')");
    else if(!strcmp(command,"selectAll"))evaluate("window.Lab&&window.Lab.clipboard('selectAll')");
}
