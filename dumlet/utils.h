#pragma once

namespace dumlet
{
    std::string format_string(const std::string fmt, ...);

    // 함수 파라미터들을 나열 할 때
    // "a, b, c" : 형태로 출력
    template<typename T>
    std::string VecToCommaStr(std::vector<T*>& v)
    {
        std::string outstr;
        for (auto i : v)
            outstr += i->toString() + ", ";

        if (!v.empty())
        {
            outstr.pop_back();
            outstr.pop_back();
        }

        return outstr;
    }

    // 함수 호출 인자등을 나열 할 때
    template<typename T>
    std::string VecToCommaName(std::vector<T*>& v)
    {
        std::string outstr;
        for (auto i : v)
            outstr += i->GetName() + ", ";

        if (!v.empty())
        {
            outstr.pop_back();
            outstr.pop_back();
        }

        return outstr;
    }

    // Singleton<Indent>::Instance().t.Pop() 과 같은 형태로 사용
    template<typename T>
    class Singleton
    {
    public:
        T t;
    private:
        Singleton() = default;
        ~Singleton() = default;
    public:
        Singleton(Singleton const& ref) = delete;

        static Singleton<T>& Instance()
        {
            static Singleton<T> s;
            return s;
        }

        Singleton& operator=(Singleton const& ref) = delete;
    };

    // indent 출력.
    class Indent
    {
    private:
        int indent_ = 0;
        int indent_backup_ = 0;
        std::string indent_str_ = "  ";

    public:
        Indent() = default;
        ~Indent() = default;

        void SetIndent(int i) { indent_ = i; }
        void Push() { indent_++; }
        void Pop() { indent_--; }
        void Reset() { indent_ = 0; }
        void TempReset() { indent_backup_ = indent_; indent_ = 0; }
        void Restore() { indent_ = indent_backup_; indent_backup_ = 0; }
        std::string Print()
        {
            int n = indent_;
            std::string outstr;
            while (n > 0)
            {
                outstr += indent_str_;
                n--;
            }
            return outstr;
        }
    };

    enum class EAstNodeKind;
    std::string PrintEAstNodeKind(EAstNodeKind kind);

    // 디버그 메세지 출력기
    class DebugMessagePrinter
    {
    private:
        std::string prefix_;
        std::string suffix_;
        Indent indent_;

    public:
        DebugMessagePrinter();
        ~DebugMessagePrinter();

        void SetPrefix(std::string s);
        void SetSuffix(std::string s);

        void Print(std::string s);

        // Indent 관련 명령어.
        void SetIndent(int i);
        void PushIndent();
        void PopIndent();
        void ResetIndent();
    };

    template<typename To, typename From>
    std::vector<To> CastVector(std::vector<From>& v)
    {
        std::vector<To> tmp_vec;
        tmp_vec.reserve(v.size());
        std::transform(v.begin(), v.end(),
            std::back_inserter(tmp_vec), [](From g) { return static_cast<To>(g); });
        return tmp_vec;
    }

    // 입력된 문자열이 16진수인지 판별
    bool isHex(const std::string& str);
    // 입력된 문자열이 10진수인지 판별
    bool isDecimal(const std::string& str);
}

std::string GetFilename(const std::string& path);// path/filename 에서 filename만 추출
std::string ExtractFilename(const std::string& filename); // test.txt 에서 test 만 추출

#define INDENT_PRINT() Singleton<Indent>::Instance().t.Print()
#define INDENT_PUSH() Singleton<Indent>::Instance().t.Push()
#define INDENT_POP() Singleton<Indent>::Instance().t.Pop()
#define INDENT_RESET() Singleton<Indent>::Instance().t.Reset()
#define INDENT_TMPRESET() Singleton<Indent>::Instance().t.TempReset()
#define INDENT_RESTORE() Singleton<Indent>::Instance().t.Restore()


#define DEBUG_PRINT(msg) Singleton<DebugMessagePrinter>::Instance().t.Print((msg)) 
#define DEBUG_SETPREFIX(msg) Singleton<DebugMessagePrinter>::Instance().t.SetPrefix((msg)) 
