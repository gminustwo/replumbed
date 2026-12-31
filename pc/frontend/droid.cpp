// What the program asks of Android (droid.h).
//
// Copyright (C) 2026 the Replumbed authors. GPL-3.0-or-later.
#include "droid.h"

#ifdef __ANDROID__
#include <SDL.h>
#include <jni.h>
#include <unistd.h>

#include <chrono>
#include <cstdint>
#include <thread>

namespace droid
{
namespace
{
// A call of the activity's: what it makes in Java goes with it.
struct Call
{
    JNIEnv* env = (JNIEnv*)SDL_AndroidGetJNIEnv();
    jobject activity = nullptr;
    jclass kind = nullptr;

    Call()
    {
        if (!env || env->PushLocalFrame(32) != 0) { env = nullptr; return; }
        activity = (jobject)SDL_AndroidGetActivity();
        if (activity) kind = env->GetObjectClass(activity);
    }
    ~Call() { if (env) Failed(), env->PopLocalFrame(nullptr); }
    // (0: not there)
    jmethodID Find(const char* name, const char* signature)
    {
        const jmethodID m = kind ? env->GetMethodID(kind, name, signature) : nullptr;
        return Failed() ? nullptr : m;
    }
    bool Failed()
    {
        if (!env->ExceptionCheck()) return false;
        env->ExceptionDescribe();
        env->ExceptionClear();
        return true;
    }
    // (bytes as they are: Java's own way is not UTF-8 for all letters)
    jstring Text(const std::string& s)
    {
        const jclass string = env->FindClass("java/lang/String");
        const jbyteArray bytes = Bytes(s);
        return (jstring)env->NewObject(string, env->GetMethodID(string, "<init>", "([BLjava/lang/String;)V"), bytes, env->NewStringUTF("UTF-8"));
    }
    jbyteArray Bytes(const std::string& s)
    {
        const jbyteArray bytes = env->NewByteArray((jsize)s.size());
        if (bytes) env->SetByteArrayRegion(bytes, 0, (jsize)s.size(), (const jbyte*)s.data());
        return bytes;
    }
    std::string From(jstring s)
    {
        if (!s) return "";
        const jclass string = env->FindClass("java/lang/String");
        const jbyteArray bytes = (jbyteArray)env->CallObjectMethod(s, env->GetMethodID(string, "getBytes", "(Ljava/lang/String;)[B"), env->NewStringUTF("UTF-8"));
        if (Failed() || !bytes) return "";
        std::string out((size_t)env->GetArrayLength(bytes), 0);
        env->GetByteArrayRegion(bytes, 0, (jsize)out.size(), (jbyte*)out.data());
        return out;
    }
};

struct Taking
{
    const HttpTake* take;
    int status;
};
}

void Pick(const std::string& folder, bool several)
{
    Call c;
    if (!c.env) return;
    if (const jmethodID m = c.Find("pick", "(Ljava/lang/String;Z)V")) c.env->CallVoidMethod(c.activity, m, c.Text(folder), (jboolean)several);
}

float PickProgress()
{
    Call c;
    if (!c.env) return -1.0f;
    const jmethodID m = c.Find("pickProgress", "()F");
    return m ? c.env->CallFloatMethod(c.activity, m) : -1.0f;
}

std::vector<Picked> TakePicked()
{
    std::vector<Picked> out;
    Call c;
    if (!c.env) return out;
    const jmethodID m = c.Find("takePicked", "()[Ljava/lang/String;");
    const jobjectArray all = m ? (jobjectArray)c.env->CallObjectMethod(c.activity, m) : nullptr;
    if (c.Failed() || !all) return out;
    for (jsize i = 0; i < c.env->GetArrayLength(all); i++)
    {
        const jstring one = (jstring)c.env->GetObjectArrayElement(all, i);
        const std::string s = c.From(one);
        c.env->DeleteLocalRef(one);
        if (!s.empty()) out.push_back(s[0] == '!' ? Picked{"", s.substr(1)} : Picked{s, ""});
    }
    return out;
}

void PickGame(const std::string& game, const std::string& folder)
{
    Call c;
    if (!c.env) return;
    if (const jmethodID m = c.Find("pickGame", "(Ljava/lang/String;Ljava/lang/String;)V")) c.env->CallVoidMethod(c.activity, m, c.Text(game), c.Text(folder));
}

void BringGame(const std::string& game, const std::string& folder, const std::string& from)
{
    Call c;
    if (!c.env) return;
    if (const jmethodID m = c.Find("bringGame", "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;)V"))
        c.env->CallVoidMethod(c.activity, m, c.Text(game), c.Text(folder), c.Text(from));
}

void StopBringing()
{
    Call c;
    if (!c.env) return;
    if (const jmethodID m = c.Find("stopBringing", "()V")) c.env->CallVoidMethod(c.activity, m);
}

void WantSecondDisplay(bool on)
{
    Call c;
    if (!c.env) return;
    if (const jmethodID m = c.Find("bottomDisplay", "(Z)V")) c.env->CallVoidMethod(c.activity, m, (jboolean)on);
}

void Working(bool on)
{
    Call c;
    if (!c.env) return;
    if (const jmethodID m = c.Find("working", "(Z)V")) c.env->CallVoidMethod(c.activity, m, (jboolean)on);
}

float BringProgress()
{
    Call c;
    if (!c.env) return -1.0f;
    const jmethodID m = c.Find("bringProgress", "()F");
    return m ? c.env->CallFloatMethod(c.activity, m) : -1.0f;
}

bool TakeGame(Brought& one)
{
    Call c;
    if (!c.env) return false;
    const jmethodID m = c.Find("takeGame", "()[Ljava/lang/String;");
    const jobjectArray all = m ? (jobjectArray)c.env->CallObjectMethod(c.activity, m) : nullptr;
    if (c.Failed() || !all || c.env->GetArrayLength(all) != 3) return false;
    std::string s[3];
    for (jsize i = 0; i < 3; i++) s[i] = c.From((jstring)c.env->GetObjectArrayElement(all, i));
    one = {s[0], "", "", s[2]};
    if (!s[1].empty() && s[1][0] == '!') one.problem = s[1].substr(1);
    else one.path = s[1];
    return true;
}

bool OpenFolder()
{
    Call c;
    if (!c.env) return false;
    const jmethodID m = c.Find("openFolder", "()Z");
    return m && c.env->CallBooleanMethod(c.activity, m);
}

int Http(const std::string& url, const std::string* data, const std::string& contentType, const std::string& userAgent, const HttpTake& take)
{
    Call c;
    if (!c.env) return 0;
    const jmethodID m = c.Find("http", "(Ljava/lang/String;[BLjava/lang/String;Ljava/lang/String;J)I");
    if (!m) return 0;
    Taking to{&take, 0};
    const int status = c.env->CallIntMethod(c.activity, m, c.Text(url), data ? c.Bytes(*data) : nullptr, c.Text(contentType), c.Text(userAgent), (jlong)(intptr_t)&to);
    return c.Failed() ? 0 : status;
}

void StartAgain(const std::vector<std::string>& args)
{
    {
        Call c;
        const jmethodID m = c.env ? c.Find("relaunch", "([Ljava/lang/String;)V") : nullptr;
        if (m)
        {
            const jobjectArray all = c.env->NewObjectArray((jsize)args.size(), c.env->FindClass("java/lang/String"), nullptr);
            for (size_t i = 0; i < args.size(); i++) c.env->SetObjectArrayElement(all, (jsize)i, c.Text(args[i]));
            c.env->CallVoidMethod(c.activity, m, all);
        }
    }
    // (the new one ends this one)
    std::this_thread::sleep_for(std::chrono::seconds(3));
    _exit(0);
}

std::string Install(const std::string& apk, const std::function<bool()>& stop)
{
    {
        Call c;
        const jmethodID m = c.env ? c.Find("install", "(Ljava/lang/String;)V") : nullptr;
        if (!m) return "Android did not install it.";
        c.env->CallVoidMethod(c.activity, m, c.Text(apk));
    }
    while (!stop())
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
        Call c;
        const jmethodID m = c.env ? c.Find("installOutcome", "()Ljava/lang/String;") : nullptr;
        if (!m) break;
        if (const jstring s = (jstring)c.env->CallObjectMethod(c.activity, m)) return c.From(s);
    }
    return "It was not installed.";
}

std::string Device()
{
    Call c;
    if (!c.env) return "";
    const jmethodID m = c.Find("device", "()Ljava/lang/String;");
    return m ? c.From((jstring)c.env->CallObjectMethod(c.activity, m)) : "";
}
}

// data null: the answer's status comes first, as the size.
extern "C" JNIEXPORT jboolean JNICALL Java_io_github_gminustwo_replumbed_ReplumbedActivity_taken(JNIEnv* env, jclass, jlong to, jbyteArray data, jint size)
{
    droid::Taking& t = *(droid::Taking*)(intptr_t)to;
    if (!data) return t.status = size, JNI_TRUE;
    char part[65536];
    if (size > (jint)sizeof part) return JNI_FALSE;
    env->GetByteArrayRegion(data, 0, size, (jbyte*)part);
    return (*t.take)(t.status, part, (size_t)size) ? JNI_TRUE : JNI_FALSE;
}
#endif
