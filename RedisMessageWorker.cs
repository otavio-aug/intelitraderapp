using StackExchange.Redis;

namespace RedisQueueServer;

public sealed class RedisMessageWorker : BackgroundService {
    private const string StreamName = "whatsapp:messages";
    private const string GroupName = "dotnet-monitor";
    private const string ConsumerName = "dotnet-1";

    private readonly IConnectionMultiplexer _redis;
    private readonly ILogger<RedisMessageWorker> _logger;

    public RedisMessageWorker(IConnectionMultiplexer redis, ILogger<RedisMessageWorker> logger) {
        _redis = redis;
        _logger = logger;
    }

    protected override async Task ExecuteAsync(CancellationToken stoppingToken) {
        IDatabase database = _redis.GetDatabase();

        await CreateConsumerGroupAsync(database);

        Console.WriteLine($"Listening to stream: {StreamName}");

        while (!stoppingToken.IsCancellationRequested) {
            try {
                StreamEntry[] messages = await database.StreamReadGroupAsync(
                        StreamName,
                        GroupName,
                        ConsumerName,
                        ">",
                        count: 10);

                if (messages.Length == 0) {
                    await Task.Delay(500, stoppingToken);
                    continue;
                }

                foreach (StreamEntry message in messages) {
                    PrintMessage(message);

                    await database.StreamAcknowledgeAsync(
                        StreamName,
                        GroupName,
                        message.Id);
                }
            }
            catch (OperationCanceledException) when (stoppingToken.IsCancellationRequested) {
                break;
            }
            catch (Exception exception) {
                _logger.LogError(
                    exception,
                    "Erro ao ler mensagens do Redis");

                await Task.Delay(1000, stoppingToken);
            }
        }
    }

    private static async Task CreateConsumerGroupAsync( IDatabase database) {
        try {
            await database.StreamCreateConsumerGroupAsync(
                StreamName,
                GroupName,
                "0-0",
                createStream: true);
        }
        catch (RedisServerException exception) when (exception.Message.Contains("BUSYGROUP")) {
            // O grupo já existe.
        }
    }

    private static void PrintMessage(StreamEntry message) {
        Console.WriteLine();
        Console.WriteLine($"Redis message: {message.Id}");

        foreach (NameValueEntry field in message.Values)
        {
            Console.WriteLine($"{field.Name}: {field.Value}");
        }

        Console.WriteLine();
    }
}