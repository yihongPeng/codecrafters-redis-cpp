#include <string>
#include <unordered_map>
#include <vector>
#include <mutex>


// 单例写法
class KVStore
{
public:
    static KVStore &instance()
    {
        static KVStore ins;
        return ins;
    }
    void set(const std::string &key, const std::string &val)
    {
        std::lock_guard<std::mutex> lk(mtx_);
        data_[key] = val;
    }
    std::string get(const std::string &key)
    {
        std::lock_guard<std::mutex> lk(mtx_);
        auto it = data_.find(key);
        if (it == data_.end())
            return "";
        return it->second;
    }

private:
    KVStore() = default;
    std::mutex mtx_;
    std::unordered_map<std::string,std::string> data_;
};

struct client
{
    int argc{};
    std::vector<std::string> argv{};
};
using RedisFuncPointer = std::string (*)(client *);
struct command
{
    int check_argc;
    RedisFuncPointer p;
};
std::string PING_Func(client *c)
{
    return "+PONG\r\n";
}
std::string ECHO_Func(client *c)
{
    std::string &res = c->argv[1];
    return "$" + std::to_string(res.size()) + "\r\n" + res + "\r\n";
}
std::string SET_Func(client *c)
{
    KVStore::instance().set(c->argv[1],c->argv[2]);
    return "+OK\r\n";
}
std::string GET_Func(client *c)
{
    std::string res = KVStore::instance().get(c->argv[1]);
    if(res.empty()){
        return "$-1\r\n";
    }
    return "$" + std::to_string(res.size()) + "\r\n" + res + "\r\n";
}
class Parser
{
private:
public:
    Parser(/* args */) : state_(State::head) {}
    ~Parser() {}
    std::unordered_map<std::string, command> comtable_{
        {"PING", {1, PING_Func}},
        {"ECHO", {2, ECHO_Func}},
        {"SET", {3, SET_Func}},
        {"GET", {2, GET_Func}}
        };
    enum class Status
    {
        Invalid,
        Ready,
        NeedMore
    };
    enum class State
    {
        head,
        size,
        arg
    };
    State state_{};
    struct client current_cmd_{};
    int receive_argc_{};
    int current_arg_len_{};
    Status parse(std::string &pending)
    {
        if (!pending.size())
        {
            return Status::NeedMore;
        }
        if (state_ == State::head)
        {
            if (pending.at(0) != '*')
                return Status::Invalid;
            auto it = pending.find("\r\n");
            if (it != std::string::npos)
            {
                current_cmd_.argc = std::stoi(pending.substr(1, it - 1));
                state_ = State::size;
                pending.erase(0, it + 2);
                return parse(pending);
            }
            return Status::NeedMore;
        }
        if (state_ == State::size)
        {
            if (pending.at(0) != '$')
                return Status::Invalid;
            auto it = pending.find("\r\n");
            if (it != std::string::npos)
            {
                current_arg_len_ = std::stoi(pending.substr(1, it - 1));
                state_ = State::arg;
                pending.erase(0, it + 2);
                return parse(pending);
            }
            return Status::NeedMore;
        }
        if (state_ == State::arg)
        {
            if (pending.size() < current_arg_len_ + 2)
            {
                return Status::NeedMore;
            }
            if (pending.substr(current_arg_len_, 2) != "\r\n")
            {
                return Status::Invalid;
            }

            std::string arg = pending.substr(0, current_arg_len_);
            current_cmd_.argv.push_back(arg);
            receive_argc_++;
            pending.erase(0, current_arg_len_ + 2);
            if (receive_argc_ == current_cmd_.argc)
            {
                receive_argc_ = 0;
                state_ = State::head;
                return Status::Ready;
            }
            state_ = State::size;
            return parse(pending);
        }
        return Status::NeedMore;
    }
    void clear()
    {
        current_cmd_ = {};
        receive_argc_ = 0;
        current_arg_len_ = 0;
    }
    std::string getResponse()
    {
        return comtable_[current_cmd_.argv[0]].p(&current_cmd_);
    }
};
