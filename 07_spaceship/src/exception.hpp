#pragma once

#include <exception>
#include <string>

// интерфейс для исключения
// наследуется от std::exception, чтобы очередь команд перехватывала
// исключения проекта и стандартной библиотеки одним базовым типом
class IException : public std::exception {
    std::string _str;
public:
    IException(const std::string& str): _str(str) {};
    const char* what() const noexcept override {
        return _str.c_str();
    };
    ~IException() override = default;
};

// пример исключения
class SendException: public IException {
public:
    using IException::IException;
    ~SendException() override = default;
};

// исключение для комманд
class CommandException: public IException {
public:
    using IException::IException;
    ~CommandException() override = default;
};
